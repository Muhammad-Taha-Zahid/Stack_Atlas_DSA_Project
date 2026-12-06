# StackAtlas

A multi-community search engine built on the Brin and Page design. CS-250 Data Structures and Algorithms, NUST SEECS (BESE 16 A), Prof. Dr. Faisal Shafait.

StackAtlas searches about 100,000 question-and-answer threads from ten Stack Exchange communities. It follows the structures from "The Anatomy of a Large-Scale Hypertextual Web Search Engine": a lexicon, hit lists, a forward index and a single inverted index. All index data is stored in our own files. No database is used.

## Team

| Member | Reg. No. | Main responsibility (Deliverable 2) |
| --- | --- | --- |
| Uswa Fatima | 575207 | Data preparation (Python), sample data, tokenizer, lexicon, build pipeline (`main.cpp`) |
| Muhammad Taha Zahid | 552980 | Hit packing, forward index |
| Muhammad Asadullah | 576339 | Inverted index, CMake, tests |

## Project Status

| # | Deliverable | Deadline | Status |
| --- | --- | --- | --- |
| 1 | Project proposal | 15 Nov 2026 | Done |
| 2 | Lexicon, forward index, inverted index | 29 Nov 2026 | Done |
| 3 | Barrels | 6 Dec 2026 | Current |
| 4 | Complete submission | 16 Dec 2026 | Planned |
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

We use a hybrid C++ and Python design.

| Language | Used for |
| --- | --- |
| C++17 | Lexicon, forward index, inverted index (later: barrels, search, ranking, Trie, semantic similarity) |
| Python 3.12 | Dataset extraction and cleaning, tests |
| TypeScript / React | User interface (later deliverable) |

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
- Posting lists are sorted by docID, which makes multi-word intersection fast in a later deliverable.

## Repository Structure

Update this section if file names change.

```
stackatlas/
├── README.md
├── .gitignore
├── data/
│   └── sample/
│       ├── cs.stackexchange.com/Posts.xml
│       ├── cooking.stackexchange.com/Posts.xml
│       └── docs.tsv               # output of prepare_data.py
├── python/
│   ├── prepare_data.py            # Posts.xml -> docs.tsv, prints median word count
│   ├── requirements.txt
│   └── tests/
│       └── test_prepare_data.py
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
│   │   ├── build_inverted.hpp/.cpp # pass 3, one inverted barrel at a time
│   │   ├── lookup_word.hpp/.cpp   # one word from its full barrel
│   │   ├── barrel_loader.hpp/.cpp # selective loading for a query, with stats
│   │   └── main.cpp               # build_index: build, --lookup, --query
│   └── tests/                     # GoogleTest
│       ├── test_tokenizer.cpp
│       ├── test_forward_index.cpp
│       ├── test_inverted_index.cpp
│       ├── test_barrels.cpp
│       ├── test_tiers.cpp
│       ├── test_build_inverted.cpp
│       ├── test_lookup_word.cpp
│       └── test_barrel_loader.cpp
└── output/                        # generated index files (git-ignored)
```

## Requirements

- Python 3.12 and `pip install lxml pytest`
- A C++17 compiler (g++ 9+ or MSVC 2019+)
- CMake 3.16+ (GoogleTest is downloaded automatically by CMake)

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

### 3. Build the indexes

```bash
./build/build_index --docs ../output/docs.tsv --out ../output
```

This runs all three passes and writes 64 forward barrels, the inverted barrels (`full_KK` and `short_KK`, each with its offset table), `barrels.txt` and `lexicon.txt`.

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

### 6. Run tests

```bash
# Python
cd python && pytest

# C++
cd cpp && ctest --test-dir build --output-on-failure
```

## Output File Formats

These are the final layouts of all index files.

| File | Contents |
| --- | --- |
| `docs.tsv` | One document per line. Columns: docID, site, score, viewCount, answerCount, hasAccepted, creationDate, title, tags, questionText, answerText, codeText. Tabs and newlines in text are escaped. |
| `lexicon.txt` | One line per word: word, wordID, docFreq, barrelID, offset, length, shortOffset, shortLength |
| `barrels.txt` | One line per inverted barrel: barrelID, firstWordID, endWordID (exclusive), numWords, postings |
| `forward_XX.bin` | For each document with a word in this barrel: docID (uint32), numWords (uint32), then for each word sorted by wordID: wordID (uint32), numHits (uint16), then numHits hits (uint16 each) |
| `full_KK.bin` | For each word of barrel KK in wordID order, one block: docCount (uint32), then for each document sorted by docID: docID (uint32), hitCount (uint16), then hitCount hits (uint16 each) |
| `short_KK.bin` | Same layout, but only title and tag hits. Documents without such a hit and words without any are left out |
| `full_KK.idx`, `short_KK.idx` | One 16 byte entry per word in wordID order: wordID (uint32), offset (uint64, byte position of the word's block in the matching .bin file), length (uint32, size of the block in bytes) |

Numbers are written field by field in the machine's native byte order (little endian on x86), so there is no struct padding. To look up a word, read its offset and length from `lexicon.txt` (the same values are in the .idx file), seek to `offset` in the .bin file and read `length` bytes. The whole file is never loaded. Hits are stored as plain uint16 values, their bit layout (3 bits field type, 13 bits position) comes from the forward index. See `docs/file_formats.md` for every file.

## Team Contributions (Deliverable 2)

| Member | Files / components | Git commits |
| --- | --- | --- |
| Uswa Fatima | `prepare_data.py`, Python tests, tokenizer, doc_reader, `field.hpp`, lexicon, `lexicon.txt`, `main.cpp`, sample data | see `git log --author` |
| Muhammad Taha Zahid | hits, forward_index, forward index test | see `git log --author` |
| Muhammad Asadullah | inverted_index, CMake, C++ tests, README | see `git log --author` |

Commit history is the source of truth for individual contributions.

## Git Workflow

- Public GitHub repository, as required by the course
- Feature branches merged through pull requests
- Conventional commit messages: `feat:`, `fix:`, `docs:`, `test:`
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
  - J. Pennington et al., "GloVe: Global Vectors for Word Representation," EMNLP 2014 (used in a later deliverable).

## Output file details
Exact byte layouts of every index file are in [docs/file_formats.md](docs/file_formats.md).

