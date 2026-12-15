# StackAtlas

A multi-community search engine built on the Brin and Page design. CS-250 Data Structures and Algorithms, NUST SEECS (BESE 16 A), Prof. Dr. Faisal Shafait.

StackAtlas searches about 105,000 question-and-answer threads from ten Stack Exchange communities. It follows the structures from "The Anatomy of a Large-Scale Hypertextual Web Search Engine": a lexicon, hit lists, a forward index and an inverted index split into barrels, so a query only loads the parts of the index that hold its words. All index data is stored in our own files. No database is used.

## Live Demo

| Part | URL |
| --- | --- |
| Web UI (Vercel) | https://ui-gamma-flax.vercel.app |
| API (Render) | https://stackatlas-api.onrender.com (try `/health`, `/docs`, `/search?q=bread+flour+yeast`) |

The deployed demo runs on the small sample data (66 documents). Semantic search is off online because the GloVe file is not in the Docker image; run the project locally to see it. The API runs on a free Render instance that sleeps when idle, so the first request after a pause can take up to a minute.

## Team

| Member | Reg. No. | Deliverable 2 | Deliverable 3 |
| --- | --- | --- | --- |
| Muhammad Asadullah | 576339 | Inverted index, CMake, tests | Pass 3 one barrel at a time, `BarrelLoader` with read stats, `--query`, FastAPI wrapper |
| Uswa Fatima | 575207 | Data preparation (Python), sample data, tokenizer, lexicon, build pipeline (`main.cpp`) | Balanced barrel boundaries (`barrels.txt`), short and full tiers, lexicon offsets, regression test, README results |
| Muhammad Taha Zahid | 552980 | Hit packing, forward index | VarInt and delta encoding of posting lists (`barrel_codec.hpp`), decoding in the loader |

## Project Status

| # | Deliverable | Deadline | Status |
| --- | --- | --- | --- |
| 1 | Project proposal | 15 Nov 2026 | Done |
| 2 | Lexicon, forward index, inverted index | 29 Nov 2026 | Done |
| 3 | Barrels | 6 Dec 2026 | Done |
| 4 | Complete submission | 16 Dec 2026 | Current |
| 5 | Presentation and viva | 18 Dec 2026 | Planned |

## Dataset

- Source: Stack Exchange Data Dump, 31 Dec 2025 (Internet Archive)
- Sites: Computer Science, Software Engineering, Biology, Chemistry, History, Philosophy, Law, Academia, Travel, Seasoned Advice (cooking)
- Files used: Posts.xml from each site archive
- One document: one question thread (title, tags, question body, accepted answer and up to two top-scored answers)
- Metadata kept for ranking: Score, ViewCount, AcceptedAnswerId, AnswerCount, CreationDate, site name
- License: Creative Commons Attribution-ShareAlike (CC BY-SA 2.5, 3.0 or 4.0 depending on post date). Any data subset in this repo carries the same license, and results will link back to the original posts.

The full dump is not stored in this repo. Only a small sample is included in `data/sample/`.

## Architecture

We use a hybrid C++ and Python design with a React front end.

| Layer | Used for |
| --- | --- |
| C++17 | Lexicon, forward index, inverted index in barrels, tiers, selective loading, document store, ranking |
| Python 3.12 | Dataset extraction and cleaning, FastAPI wrapper, tests |
| React (Vite) | Web UI: search, autocomplete, pagination, add content page |
| Docker, Render, Vercel | Deployment of the API and the UI |

```
Browser (React UI, Vercel)
      |  HTTPS, JSON
      v
FastAPI (python/api, Docker on Render)
      |  runs the C++ program and parses its output
      v
build_index (C++)  ->  lexicon.txt + barrels (full_KK / short_KK)
```

### Indexing pipeline

```
Posts.xml (per site)
      |  prepare_data.py   (parse, clean, sample)
      v
  docs.tsv
      |  build_index  pass 1
      v
  lexicon (word -> wordID, document frequency)
      |  build_index  pass 2
      v
  forward index (64 barrels, split by wordID range, 2-byte hits)
      |  build_index  pass 3  (barrels.txt cuts wordIDs into balanced barrels)
      v
  inverted barrels: full_KK.bin/.idx (all hits) + short_KK.bin/.idx (title and tag hits)
      |
      v
  lexicon.txt (word, wordID, docFreq, barrelID, offset, length, shortOffset, shortLength)
```

### Key design choices

- Hits are 2 bytes: 3 bits for the field type (title, tag, question, answer, code) and 13 bits for the word position (capped at 8191).
- No stemming. Tokens are lowercase alphanumeric, so they stay consistent with GloVe vectors and autocomplete later.
- Stop words are indexed, so a query like "data structures and algorithms" can match all four words.
- Forward index is split into 64 barrels by equal wordID ranges. wordIDs are given in first-seen order, so common words get small IDs and equal ranges would make the first barrels huge.
- The inverted index uses its own barrels (Deliverable 3). `BarrelMap::balanced` cuts the wordIDs into 64 contiguous ranges that hold about the same number of postings (sum of docFreq). Ranges stay contiguous, so offset tables stay sorted by wordID. The ranges are saved in `barrels.txt`.
- Pass 3 builds one inverted barrel at a time. For barrel k it reads only the forward barrels that touch its wordID range, keeps the words inside the range and writes two tiers: `full_KK` (every hit) and `short_KK` (title and tag hits only), as in Brin and Page section 4.2.6.
- A query does not load whole barrels. `BarrelLoader` takes the query words, reads barrelID, offset and length from the lexicon, opens only the barrel files of those words and reads only their blocks. It reads the short tier first. If fewer than 10 documents contain all the words, it reads the full tier of the same words too. It reports how many barrel files it opened and how many bytes it read.
- Posting lists are sorted by docID, which makes multi-word intersection fast.
- Posting lists are compressed: each docID is stored as the gap from the previous docID, and gaps and hit counts are written as base-128 VarInts (1 byte for values below 128). Hits stay 2 bytes.

## Search and Ranking

`build_index --search` (class `SearchEngine`) loads the posting lists of the query words through `BarrelLoader`, intersects or merges them, scores the candidate documents and reads the title, tags and a snippet of the top results from a direct-seek document store (`DocStore`).

The score adds up, for every query word in a document:

- a weight for the field of each hit: title 5.0, tag 4.0, question 2.0, answer 1.5, code 1.0
- a proximity bonus when query words are close to each other (adjacent words get the biggest bonus)
- a small bonus for hits near the start of a field

The weights are in `ScoreWeights` in `cpp/src/search.hpp`. The `/search` endpoint of the API returns documents that match all query words. Documents with more exact word matches come first. The score is the field weight of the hits (title 5, tag 4, question 2, answer 1, code 1), with a lower weight for similar words, multiplied by a boost for score, views, accepted answer and newer creation date.

### Autocomplete, semantic search and new documents

- Autocomplete: a trie built from the lexicon (`trie.cpp`), served by `GET /suggest`.
- Semantic search: GloVe word vectors find words with a similar meaning (`semantic.cpp`). It needs the GloVe file (see How to Run).
- New documents: `POST /add` puts them into a delta barrel (`delta_barrel.cpp`), which is merged without rebuilding the whole index.

## Web UI

The React UI is in `ui/` (Vite). It has:

- a search box with an autocomplete dropdown (keyboard support, ARIA combobox)
- results with title, score, answers, views, date and tags, paginated 10 per page
- the list of similar words that were also searched, when semantic search is on
- an "Add content" page with a form and file upload (JSON or plain text)
- a responsive layout and visible keyboard focus, skip link and labelled inputs

The autocomplete calls `GET /suggest?q=` and the add page calls `POST /add`.

## Barrel Results (Deliverable 3)

Measured on the sample data in `data/sample/` (66 documents, 1,711 words, 5,362 postings, 7,906 hits). Run `build_index` and `--query` as in "How to Run" to get the same numbers.

### Balancing

Postings per barrel, 64 barrels. Equal ranges is the Deliverable 2 split (same number of words per barrel). Balanced is `BarrelMap::balanced` (same number of postings per barrel).

| Split | Smallest barrel | Average | Largest barrel | Largest / average |
| --- | --- | --- | --- | --- |
| Equal wordID ranges | 10 | 83.8 | 356 | 4.25 |
| Balanced by postings | 69 | 83.8 | 139 | 1.66 |

On disk, the forward barrels (equal ranges) go from 88 to 4,264 bytes. The balanced inverted `full_KK.bin` barrels go from 316 to 1,108 bytes.

### Encoding

| Inverted index | Size |
| --- | --- |
| Deliverable 2 layout (uint32 docID, uint16 hit count, uint16 hits) | 54,828 bytes |
| VarInt + delta, all 64 `full_KK.bin` files | 26,536 bytes (48 percent) |
| VarInt + delta, all 64 `short_KK.bin` files (title and tag hits) | 3,248 bytes |

### Selective loading

Each query below reads only the blocks of its own words. Every other barrel is never opened.

| Query | Barrel files opened | Bytes read |
| --- | --- | --- |
| `algorithm` | 2 (1 short, 1 full) | 54 |
| `graph` | 2 (1 short, 1 full) | 32 |
| `binary search tree` | 2 (1 short, 1 full) | 172 |
| `bread flour yeast` | 5 (2 short, 3 full) | 106 |

The three words of `binary search tree` have nearby wordIDs, so they share one barrel. The short tier is read first. On the small sample fewer than 10 documents match, so the full tier is read too.

### Correctness

`cpp/tests/test_barrels_regression.cpp` builds the sample index both ways: the Deliverable 2 way (one inverted file with every word) and the barrel way. It checks that every word gets the same documents and hits from its barrel, that every short list is the full list with only title and tag hits, and that a one-word query opens at most one barrel file per tier.

## Results on 105,000 Documents

Measured on the full corpus: 105,000 documents (10 sites x 10,500 threads), built with `python/benchmark_100k.py`.

| Measurement | Result |
| --- | --- |
| 1-word query (C++ search, average) | 2.61 ms |
| 5-word query (C++ search, average) | 180.10 ms |
| Add documents and merge the delta barrel | 1.06 s |
| Peak memory of the benchmark (HWM) | 154.53 MB |

Live memory with the API running (`ps` RSS): the Python worker 178.40 MiB and the C++ index server (`--serve`) 109.51 MiB, 287.91 MiB together. With the reloader and the resource tracker the whole process group uses 332.38 MiB, far below 2 GB.

### Known limitation

The table above times the C++ search. Through the Python API (`Engine.search`, with `semantic=True`) a very common word is slow: the query `the` matches 103,889 documents and took about 4.56 s. The API parses, scores and sorts every matching document before it cuts out the requested page. Queries with specific words, which is the normal case, stay well within the targets. A fix would be to score only the top candidates or to cap very common words.

## Repository Structure

```
stackatlas/
├── README.md
├── Dockerfile                     # builds build_index and the sample index, runs the API
├── .dockerignore
├── .gitignore
├── data/
│   └── sample/
│       ├── cs.stackexchange.com/Posts.xml
│       ├── cooking.stackexchange.com/Posts.xml
│       └── docs.tsv               # output of prepare_data.py
├── docs/
│   └── file_formats.md            # exact byte layout of every index file
├── python/
│   ├── prepare_data.py            # Posts.xml -> docs.tsv, prints median word count
│   ├── requirements.txt
│   ├── benchmark_100k.py          # builds and checks the large index
│   ├── api/
│   │   ├── engine.py              # runs build_index and parses its output
│   │   └── main.py                # FastAPI endpoints
│   └── tests/
│       ├── test_prepare_data.py
│       └── test_api.py
├── ui/                            # React UI (Vite)
│   ├── package.json
│   ├── .env.production            # API URL used by the production build
│   └── src/
│       ├── main.jsx
│       ├── App.jsx                # search page, autocomplete, pagination, add content page
│       ├── api.js                 # calls to the API
│       └── index.css
├── cpp/
│   ├── CMakeLists.txt
│   ├── src/
│   │   ├── field.hpp              # field types (title, tag, question, answer, code)
│   │   ├── tokenizer.hpp/.cpp
│   │   ├── doc_reader.hpp/.cpp    # reads docs.tsv
│   │   ├── lexicon.hpp/.cpp
│   │   ├── hits.hpp/.cpp
│   │   ├── forward_index.hpp/.cpp
│   │   ├── inverted_index.hpp/.cpp
│   │   ├── barrels.hpp/.cpp       # BarrelMap: balanced wordID ranges, barrels.txt
│   │   ├── tiers.hpp/.cpp         # short and full tier, barrel file names
│   │   ├── barrel_codec.hpp       # VarInt and delta encoding of posting lists
│   │   ├── build_inverted.hpp/.cpp # pass 3, one inverted barrel at a time
│   │   ├── lookup_word.hpp/.cpp   # one word from its full barrel
│   │   ├── barrel_loader.hpp/.cpp # selective loading for a query, with stats
│   │   ├── doc_store.hpp/.cpp     # direct-seek document metadata
│   │   ├── search.hpp/.cpp        # ranking and retrieval engine
│   │   ├── trie.hpp/.cpp          # autocomplete
│   │   ├── semantic.hpp/.cpp      # similar words with GloVe
│   │   ├── delta_barrel.hpp/.cpp  # adding new documents
│   │   └── main.cpp               # build_index: build, --lookup, --query, --search
│   └── tests/                     # GoogleTest
└── output/                        # generated index files (git-ignored)
```

## Requirements

- Python 3.12 and `pip install -r python/requirements.txt` (lxml, pytest, fastapi, uvicorn, httpx)
- A C++17 compiler (g++ 9+ or MSVC 2019+)
- CMake 3.16+ (GoogleTest is downloaded automatically by CMake)
- Node.js 20+ and npm, only for the UI

## How to Run

### 1. Prepare the data (Python)

```bash
cd python
python prepare_data.py --input-dir ../data/sample --out ../output/docs.tsv --per-site 10000
```

For the full dataset, put each site's Posts.xml in its own folder under one input directory and point `--input-dir` at it. The script prints the number of documents and the median and mean word count per document.

### 2. Build the C++ indexer

Linux / macOS:

```bash
cd cpp
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Windows (Developer Command Prompt):

```bash
cd cpp
cmake -S . -B build
cmake --build build --config Release
```

If you pull new `.cpp` files, run the `cmake -S ... -B ...` line again. CMake only looks for new files when it configures.

### 3. Build the indexes

```bash
./build/build_index --docs ../output/docs.tsv --out ../output
```

This runs all three passes and writes 64 forward barrels, the inverted barrels (`full_KK` and `short_KK`, each with its offset table), `barrels.txt` and `lexicon.txt`.

### GloVe vectors (for semantic search)

Download GloVe 6B and keep the 100d file at `data/glove/glove.6B.100d.txt`. The folder is git-ignored. From the repository root (Windows cmd):

```
mkdir data\glove
curl -L -o data\glove\glove.6B.zip https://nlp.stanford.edu/data/glove.6B.zip
tar -xf data\glove\glove.6B.zip -C data\glove glove.6B.100d.txt
```

The API picks the file up from that path, or from `STACKATLAS_GLOVE`. Without it, search still works with exact words only.

### 4. Look up a word (demo)

```bash
./build/build_index --out ../output --lookup python
```

Prints the docIDs that contain the word, with each hit's field type and position. It reads one block of one full barrel.

### 5. Load only the barrels of a query (demo)

```bash
./build/build_index --out ../output --query "binary search tree"
```

Prints how many documents each word has, which tier was used and how many documents contain all the words. The last line shows how many barrel files were opened and how many bytes were read, for example `barrels opened: 4 (2 short, 2 full), bytes read: 142 (52 short, 90 full)`.

### 6. Search with ranking (demo)

```bash
./build/build_index --out ../output --search "binary search tree" --top 5
```

Adds `--and` to return only documents that contain every query word. Prints the ranked documents with score, tags and a snippet.

### 7. Run tests

```bash
# Python
cd python && pytest

# C++
cd cpp && ctest --test-dir build --output-on-failure
```

The API tests in `python/tests/test_api.py` need the `build_index` binary and an index of the sample data. If they are missing, those tests are skipped. Set the environment variables from step 8 to point at them.

### 8. Run the API (FastAPI wrapper)

The wrapper in `python/api/` runs the C++ `build_index` binary and returns JSON, so the UI never touches the index files.

```bash
pip install -r python/requirements.txt
cd python
uvicorn api.main:app --reload
```

Open http://127.0.0.1:8000/docs to try the endpoints: `/search?q=binary+search+tree`, `/lookup/{word}`, `/doc/{doc_id}` and `/health`. By default the API uses `cpp/build/build_index`, `output/` and `output/docs.tsv`. Set `STACKATLAS_BIN`, `STACKATLAS_INDEX` and `STACKATLAS_DOCS` to use other paths.

| Endpoint | What it returns |
| --- | --- |
| `GET /search?q=&limit=&offset=` | Documents that match all query words (similar words count too when `semantic=true`), ranked, with `total`, the page of results and the barrel and byte statistics of the loader |
| `GET /suggest?q=` | Autocomplete suggestions for what has been typed |
| `POST /add` | Adds a JSON list of documents (`title`, `site`, `tags`, `body`), up to 500 at a time |
| `GET /lookup/{word}` | The posting list of one word |
| `GET /doc/{id}` | Title, site and tags of one document |
| `GET /health` | Whether the binary and the index were found, and the number of documents |

### 9. Run the UI

```bash
cd ui
npm install
npm run dev
```

Open http://localhost:5173. The UI calls the API at `http://127.0.0.1:8000` by default. Set `VITE_API_URL` to use another API. `npm run build` creates the production build in `ui/dist`, using the URL in `ui/.env.production`.

## Deployment

- **API:** the `Dockerfile` in the repository root installs g++ and CMake, builds `build_index`, builds the index from `data/sample/docs.tsv` and starts `uvicorn` on `$PORT`. It is deployed as a Docker web service on Render (free instance).
- **UI:** `ui/` is deployed on Vercel with the Vercel CLI (`npx vercel --prod` from the `ui` folder). The production build gets the API address from `ui/.env.production`.

To run the API with Docker locally:

```bash
docker build -t stackatlas-api .
docker run -p 8000:8000 stackatlas-api
```

## Output File Formats

These are the final layouts of all index files.

| File | Contents |
| --- | --- |
| `docs.tsv` | One document per line. Columns: docID, site, score, viewCount, answerCount, hasAccepted, creationDate, title, tags, questionText, answerText, codeText. Tabs and newlines in text are escaped. |
| `lexicon.txt` | One line per word: word, wordID, docFreq, barrelID, offset, length, shortOffset, shortLength |
| `barrels.txt` | One line per inverted barrel: barrelID, firstWordID, endWordID (exclusive), numWords, postings |
| `forward_XX.bin` | For each document with a word in this barrel: docID (uint32), numWords (uint32), then for each word sorted by wordID: wordID (uint32), numHits (uint16), then numHits hits (uint16 each) |
| `full_KK.bin` | For each word of barrel KK in wordID order, one block. For each document sorted by docID: docID gap (VarInt, the first one is the docID itself), hitCount (VarInt), then hitCount hits (uint16 each) |
| `short_KK.bin` | Same layout, but only title and tag hits. Documents without such a hit and words without any are left out |
| `full_KK.idx`, `short_KK.idx` | One 16 byte entry per word in wordID order: wordID (uint32), offset (uint64, byte position of the word's block in the matching .bin file), length (uint32, size of the block in bytes) |

Numbers are written field by field in the machine's native byte order (little endian on x86), so there is no struct padding. To look up a word, read its offset and length from `lexicon.txt` (the same values are in the .idx file), seek to `offset` in the .bin file and read `length` bytes. The whole file is never loaded. Exact byte layouts of every index file are in [docs/file_formats.md](docs/file_formats.md).

## Team Contributions

| Member | Deliverable 2 | Deliverable 3 | Deliverable 4 |
| --- | --- | --- | --- |
| Muhammad Asadullah | inverted_index, CMake, C++ tests, README | `build_inverted`, `lookup_word`, `barrel_loader`, `--query`, FastAPI wrapper and its tests | React UI, `POST /add`, Dockerfile, deployment on Render and Vercel, final README |
| Uswa Fatima | `prepare_data.py`, Python tests, tokenizer, doc_reader, `field.hpp`, lexicon, `lexicon.txt`, `main.cpp`, sample data | `barrels.hpp/.cpp`, `tiers.hpp/.cpp`, lexicon offset columns, barrel and tier tests, regression test | Autocomplete and semantic search |
| Muhammad Taha Zahid | hits, forward_index, forward index test | `barrel_codec.hpp`, codec in the writer and the loader, codec tests, file format docs | `DocStore`, ranking engine and `--search`; dynamic content and benchmarks |

Commit history is the source of truth for individual contributions (`git log --author`).

## Git Workflow

- Public GitHub repository, as required by the course
- Feature branches merged through pull requests
- Conventional commit messages: `feat:`, `fix:`, `docs:`, `test:`, `chore:`
- Regular commits from every member

## Windows build notes

The old MinGW 6.3 is too old for C++17 and GoogleTest. Use MinGW 9 or newer (for example the WinLibs GCC) and the CMake from cmake.org, since the CMake bundled with some MinGW packages cannot download GoogleTest. Then build with:

```
cmake -S cpp -B build -G "MinGW Makefiles"
cmake --build build
build\run_tests.exe
```

## Academic Integrity and AI Use

All code is written and understood by the team. AI assistants were used only as learning aids, in line with the course policy. Every member can explain the code they are responsible for.

## License and Attribution

- Code: Coursework, all rights reserved
- Data: Stack Exchange content is licensed under CC BY-SA. Attribution is kept in each document's source site and post ID. Any shared subset uses the same terms.
- References:
  - S. Brin and L. Page, "The Anatomy of a Large-Scale Hypertextual Web Search Engine," 1998.
  - Stack Exchange Data Dump, 31 Dec 2025 release, Internet Archive.
  - J. Pennington et al., "GloVe: Global Vectors for Word Representation," EMNLP 2014 (used for semantic search).