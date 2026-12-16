# StackAtlas: technical documentation

CS-250 Data Structures and Algorithms. Muhammad Muthar (540395), Muhammad Saad Murtaza (543326),
Muhammad Ali (553575).

## 1. Overview

The search engine is written in **C++17** (folder `engine/`, one header per part; only the
standard library and zlib are used). The React website and a thin FastAPI layer talk to it
through the `stackatlas serve` program.


StackAtlas is a full-text search engine over the Software Engineering Stack Exchange archive
(data dump of 31 December 2025). One **document** is one question together with all of its
answers. The design follows the Google paper *"The Anatomy of a Large-Scale Hypertextual Web
Search Engine"*:

```
Posts.xml ──parser──▶ documents.jsonl ──tokenizer──▶ lexicon + forward index
                                                           │
                                                           ▼
                                       inverted index, split into 64 barrels
                                                           │
           query ──tokenizer──▶ word IDs ──▶ posting lists ─┴─▶ intersect ─▶ rank ─▶ results
```

Everything is stored in plain binary or text files. No database is used.

## 2. Dataset

| Property | Value |
|---|---|
| Source | 2025-12-31 Stack Exchange dump, file `Posts.xml` of ten sites: cs, softwareengineering, biology, chemistry, history, philosophy, law, academia, travel, cooking |
| Selection | per site the best-scored questions that have an answer, at most 10,000 (about 100,000 threads in total) |
| Document | one question thread: title, tags, body, the accepted answer and up to two more top-scored answers |
| Size (earlier whole-site run of one site, from `index/build_stats.json`): 248,930 rows read, **64,543 documents**, **median 551 words**, mean 739.2 words per document |
| Sample in repo | first 19,991 rows: 1,769 questions, **median 185 words**, mean 242 words per document |
| Licence | CC BY-SA 2.5 / 3.0 / 4.0 (per post); every result shows its licence and links to the original |

The sample comes from 2010, when answers per question were very high. The full site gives
roughly 60,000+ questions, well above the 45,000-item requirement.

## 3. Files on disk (`index/`)

| File | Content | Format |
|---|---|---|
| `documents.jsonl` | every document | one JSON object per line |
| `doc_offsets.bin` | byte offset of every line, so document *i* is read with one `seek` | 8-byte integers |
| `meta/*.bin` | votes, views, created, accepted, answer count, length per document | packed arrays indexed by doc ID |
| `lexicon.txt` | `word  df  cf`; line number = word ID | text |
| `forward_index.bin` | per document: word IDs with hit lists | 4-byte unsigned integers |
| `barrels/barrel_NNN.bin` | posting lists of one word-ID range | see §4.4 |
| `barrels/barrel_NNN.dir` | directory of a barrel: (offset, length) per word | 8-byte integers |
| `barrels/manifest.json` | barrel boundaries, number of indexed documents | JSON |
| `bigrams.tsv` | most common next words in titles (autocomplete) | text |
| `query_log.txt` | past queries (autocomplete) | text |
| `glove_vocab.txt`, `glove_vectors.npy` | GloVe vectors for our words only, normalised | text + NumPy `.npy` format (read by our own code) |

## 4. Data structures

### 4.1 Tokenizer
Text is stripped of HTML, lower-cased and split by a regular expression that keeps
programming words whole (`c++`, `c#`, `.net`, `node.js`). Stop words are **kept**, so
"data structures and algorithms" requires "and". BM25's idf makes such words count for
almost nothing in ranking. There is no stemming, which keeps the system simple and
explainable. Semantic search covers word variants (e.g. *test → tests*).

### 4.2 Lexicon
A hash map (`std::unordered_map`) from word to word ID, plus three arrays indexed by word ID: the word,
**df** (documents containing it) and **cf** (total occurrences). Lookup is O(1) on average.
Word IDs are given in order of first appearance.

### 4.3 Forward index and hit lists
For every (document, word) pair we store four **hit counts** (title, tags, question body,
answers) and up to 32 **positions**. Positions are counted across the whole document
(title first), so a small position also means "early". Counts are always exact; only the
position list is capped, because positions are used only for the proximity bonus.

### 4.4 Inverted index and barrels
For every word, a **posting list**: the documents containing it, **sorted by doc ID**. It is
stored as four parallel arrays (doc IDs, 4 counts per doc, position offsets, positions),
which are compact and are read with one call each.

The inverted index is split into **64 barrels by word-ID range**. Ranges are chosen so that
every barrel holds about the same number of postings (equal-width ranges would put all
frequent words into barrel 0). It is built in three memory-safe steps:

1. **choose boundaries** with prefix sums of df;
2. **partition**: one pass over the forward index appends every entry to its barrel's bucket
   file, and the right barrel is found by binary search over the boundaries;
3. **build each barrel** on its own: group its bucket by word and write the posting lists
   plus a directory. Lists come out already sorted, because the forward index is in doc order.

A query reads only the barrel directory it needs (cached) and then only the bytes of its
words, via `seek` + `read`.

### 4.5 Caches
An **LRU cache** written from scratch (hash map + doubly linked list, O(1) get and put) holds
512 decoded posting lists and 64 barrel directories.

### 4.6 Trie
A prefix tree over the vocabulary (words in ≥ 2 documents, weighted by df) and a second trie
over past queries (weighted by count). Every node stores its **top-5 completions**, computed
bottom-up once at start-up, so a suggestion costs O(length of prefix). New queries update
only the nodes on their path. The same trie powers **spelling correction**: a depth-first
walk computes one row of the Levenshtein table per node and prunes a branch when the whole
row exceeds the limit.

### 4.7 Delta index
Newly added documents are indexed into an in-memory inverted index (the **delta**). They get
doc IDs larger than all existing ones, so *barrel list + delta list* is still sorted. When
200 documents are waiting, or on request, a background thread merges them into the barrels.
The new barrel files are written beside the old ones without blocking searches, then
swapped in with `std::filesystem::rename` while holding the lock for a few milliseconds. New documents
are also appended to `documents.jsonl` straight away, so after a restart any document not
yet in the barrels is re-indexed into the delta.

## 5. Query processing

1. Tokenize the query. Unknown words get a spelling correction ("Showing results for …").
2. Each query word becomes a **group** of terms: just the word, or in semantic mode also its
   GloVe neighbours (cosine similarity ≥ 0.6, at most 4) with weight 0.6 × similarity.
3. Fetch posting lists: barrels + delta.
4. **AND**: intersect the groups' doc-ID lists, shortest first. Two lists of similar length use
   the **two-pointer merge**, O(m + n). If one list is more than 8 times longer, we use
   **galloping**: binary search from the last hit, O(m log n). A semantic group's list is the
   **union** of its terms, computed by a k-way merge with a min-heap.
5. If fewer than 10 documents contain every word, **relaxed matching** adds documents with
   most of the words (very common words are ignored for this). They are always ranked after
   full matches and labelled "partial match".
6. Score, take the top 200 with a **heap**, and re-rank those with the proximity bonus.
7. Build each result: highlighted title, best 36-word **snippet** (sliding window), metadata.

## 6. Ranking

```
score = Σ over query words  max over its terms ( weight × idf × BM25(weighted tf) )
      + proximity bonus      (top 200 only)
      + metadata score       (computed once per document at start-up)

weighted tf = 4·title + 3·tags + 1·body + 0.5·answers
idf         = ln(1 + (N − df + 0.5) / (df + 0.5))
BM25        = wtf·(k1 + 1) / (wtf + k1·(1 − b + b·len/avg_len)),  k1 = 1.2, b = 0.75
proximity   = 3 × (number of words) / (smallest window containing all words)
metadata    = 0.8·ln(1 + votes)  [negative votes subtract]
            + 0.5·log10(1 + views)
            + 1.0 if accepted answer (0.3 if only answered)
            + 0.6 × recency (0 = oldest post, 1 = newest)
ties        → newer post first
```

The smallest window is found with the "smallest range covering k lists" heap algorithm,
O(P log k). Logarithms stop a single hugely popular post from dominating. All weights are in
`config.h`.

## 7. Complexity summary

| Operation | Data structure | Cost |
|---|---|---|
| word → word ID | hash map | O(1) average |
| word ID → barrel | binary search over 64 boundaries | O(log B) |
| barrel → posting list | direct-address directory, one seek | O(1) + read |
| repeated posting list | LRU cache | O(1) |
| AND of lists m ≤ n | two pointers / galloping | O(m + n) / O(m log n) |
| OR of k lists | min-heap k-way merge | O(T log k) |
| top-K of C candidates | heap | O(C log K) |
| proximity window | heap over k position lists | O(P log k) |
| autocomplete | trie with cached top-K | O(prefix length) |
| spelling | trie + Levenshtein rows, pruned | far less than O(V·L²) in practice |
| add one document | tokenize + delta lists | O(document length) |

## 8. Performance

Measured with `./stackatlas benchmark`. The benchmark times 13 single-word, 9 multi-word and
10 semantic queries, each first with empty caches (cold) and then warm.

### 8.1 Full dataset on our laptop (HP Victus, i5 13th gen, 32 GB, Windows 11, g++ 16.2 `-O2`) - C++ engine

The real dump: 64,543 documents, 372,575 distinct words, 47,731,129 words indexed.

| Measure | Result |
|---|---|
| Full build (parse + lexicon + forward + inverted + barrels) | 50.7 s (parsing alone 16.5 s) |
| Start-up (load lexicon, metadata, tries) | 0.5 s |
| Single-word query, cold / warm | 4.6 ms / 4.0 ms average; worst (p95) 12.6 ms / 7.8 ms |
| Multi-word query, cold / warm | 8.8 ms / 4.4 ms average; worst (p95) 16.9 ms / 7.3 ms |
| Semantic query, cold / warm | 12.2 ms / 10.2 ms average; worst (p95) 23.5 ms / 18.6 ms |
| Autocomplete | under 0.1 ms on the server (rounds to 0.0 ms) |
| Add one document | 0.9 ms (searchable immediately) |
| Memory | 164 MB for the running server (`stackatlas.exe` working set in Task Manager; `/api/stats` reports null on Windows; limit 2 GB) |
| Index on disk (`index/`) | 1,376 MB in total: forward index 594 MB, barrels 464 MB, documents 286 MB, GloVe vectors 24 MB, lexicon 6 MB, metadata 1.5 MB |

Query length (cold cache, then warm). Targets: under 500 ms for 1 word, under 1.5 s for 5 words:

| Words in query | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|
| Average (ms) | 5.0 | 4.7 | 3.5 | 4.7 | 6.6 |
| Worst (ms) | 6.5 | 7.2 | 5.5 | 9.5 | 10.8 |

### 8.2 C++ engine on full-size synthetic data

Measured on a 2-core cloud machine with a synthetic dump of the full site's size: 65,000 questions
with 130,333 answers, 367,762 distinct words, 39.7 million words indexed (median 596 words per
document). Word frequencies follow Zipf's law, like real text.

| Measure | Result |
|---|---|
| Full build (parse + lexicon + forward + inverted + barrels) | 36.8 s (parsing alone 7.2 s) |
| Start-up (load lexicon, metadata, tries) | 1.1 s |
| Single-word query, cold / warm | 1.6 ms / 1.3 ms average; worst (p95) 6.0 ms / 2.9 ms |
| Multi-word query, cold / warm | 5.9 ms / 3.0 ms average; worst (p95) 14.0 ms / 6.2 ms |
| Semantic query, cold / warm | 12.2 ms / 10.5 ms average; worst (p95) 24.9 ms / 23.7 ms |
| Autocomplete | under 0.1 ms |
| Add one document | 1.7 ms average, 4.1 ms worst (50 documents of about 160 words); searchable immediately. Merging 52 new documents into the barrels: 0.8 s, in the background |
| Memory | 325 MB after loading; 383 MB for the running server after adding and merging (limit 2 GB) |
| Index on disk | forward index 675 MB, barrels 507 MB, documents 242 MB |

Query length (cold cache, then warm). Targets: under 500 ms for 1 word, under 1.5 s for 5 words:

| Words in query | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|
| Average (ms) | 1.7 | 1.8 | 1.6 | 2.5 | 4.2 |
| Worst (ms) | 2.3 | 2.4 | 2.0 | 6.2 | 6.2 |

Longer queries are not slower in a meaningful way, because intersection starts with the shortest list and the result can only shrink. On the real 1,769-document sample, every query type takes under 15 ms.

## 9. Tests

`./test_algorithms`, `./test_indexing` and `./test_search` run 899 checks on the engine and `python -m pytest` tests the HTTP API (GitHub Actions runs both on every push):

- the index is rebuilt by hand from the forward index and compared posting by posting with the barrels;
- intersection, union, trie spelling and the LRU cache are compared with brute force;
- ranking properties (title beats body, rare beats common, diminishing returns);
- end-to-end searches;
- adding a document, restarting, and checking that results are identical before and after a merge;
- adding documents as dataset-format JSON and XML, keeping their votes, views and dates for ranking;
- autocomplete always giving 3 to 5 suggestions when the vocabulary allows;
- the HTTP API.

## 10. Requirements checklist

| # | Requirement (project description) | Where it is met |
|---|---|---|
| 1 | Lexicon in files, a distinct index per word | `engine/lexicon.h`, `index/lexicon.txt` |
| 2 | Forward index in files | `engine/forward_index.h`, `index/forward_index.bin` |
| 3 | Inverted index in files, no database | `engine/inverted_index.h`, `index/barrels/` |
| 4 | Single-word search | `engine/search.h` |
| 5 | Multi-word search, all words required ("and" included) | intersection in `engine/intersect.h`; stop words kept |
| 6 | Semantic search with pre-trained embeddings, own matching logic, no LLMs | `engine/semantic.h` (GloVe 100d, cosine similarity, weighted OR-groups) |
| 7 | Autocomplete: 3–5 suggestions under 100 ms, using a trie | `engine/trie.h`, `engine/autocomplete.h`: under 0.1 ms on the server |
| 8 | Ranking by frequency, position and at least 2 metadata fields | `engine/ranking.h`: BM25 + field weights + proximity + 4 metadata fields |
| 9 | Barrels: divide the index and load only what is needed | 64 balanced barrels with a directory each; `seekg` + `read` + LRU cache |
| 10 | New content as JSON, plain text and through the UI | `engine/new_documents.h`; `POST /api/documents`, `/api/documents/upload` (.json, .txt, plus .xml), Add documents page |
| 11 | Queries < 500 ms (1 word) and < 1.5 s (5 words); RAM ≤ 2 GB; new document indexed < 1 min without blocking searches | section 8: about 1 ms per new document; merge runs in a background thread |
| 12 | Professional, responsive, accessible UI with autocomplete, pagination and an add-content page | `frontend/` (React): keyboard navigation, ARIA roles, focus rings, mobile layout |
| 13 | Deployed with a public URL | `Dockerfile`, `render.yaml` (Render free plan, sample subset; full scale shown locally) |
| 14 | Git: 20+ meaningful commits by every member, pushed regularly | team commit plan; GitHub Actions runs the tests on every push |

## 11. Limitations and possible improvements

- No stemming: "tree" and "trees" are different words unless semantic search is on.
- Positions are capped at 32 per word per document, which affects only proximity for very frequent words.
- GloVe 6B is trained on news and Wikipedia, so some programming words have weak neighbours.
  Vectors trained on Stack Exchange text would fit better.
- The free online demo uses the sample because of the 512 MB memory limit. Documents added
  online are lost when the free server restarts.
