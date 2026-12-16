# StackAtlas: one search box for ten Stack Exchange sites

> StackAtlas uses the C++ search engine and web API of the StackMole project (the group credits and
> `Owner:` lines in the source files are from that original code; code sharing was allowed by the
> course instructor on the condition that the interface is different). What is new here: ten sites
> instead of one, a site filter, a new interface and logo, highlighted search words, clickable links
> and a results list that shows every match.

CS-250 Data Structures and Algorithms project (BESE-2025, Prof. Dr. Faisal Shafait).
Original engine group: Muhammad Muthar (540395), Muhammad Saad Murtaza (543326), Muhammad Ali (553575).

StackAtlas indexes question threads from ten Stack Exchange sites: Computer Science, Software
Engineering, Biology, Chemistry, History, Philosophy, Law, Academia, Travel and Seasoned Advice
(cooking), taken from the 2025-12-31 data dump. It follows the design in *"The Anatomy of a
Large-Scale Hypertextual Web Search Engine"* (Brin & Page): a lexicon, a forward index, and an
inverted index split into barrels, all stored in files. No database is used.

Features:
- **ten sites in one index** (up to 10,000 threads per site). The results page lists how many matches each
  site has and narrows the search to one site; every result links to its own site
- single-word and multi-word search, with **every matching document listed** (documents that contain all
  the words first, then those with some of them). The "Every word" switch shows only full matches,
  and the page size can be 10, 25, 50 or 100. All result pages can be opened
- **search words are highlighted** in titles, snippets and in the full-document preview
- **links are clickable**: web addresses in snippets and in the preview open in a new tab, and the link
  address of every `<a href>` in the original posts is kept (shown as `name (address)`)
- semantic search using GloVe word vectors
- autocomplete under 1 ms
- "did you mean" spelling correction
- ranking with BM25, word proximity and four metadata fields
- documents can be added while the engine is running: through the web form, or as a JSON, XML
  (the dataset's own format) or plain-text file

### What is different from StackMole

- **Ten sites.** `engine/parser.h` reads `data/dump/<site>/Posts.xml` for every site (`SITES` in `config.h`),
  keeps the best-scored questions that have an answer (at most `PER_SITE_LIMIT` = 10,000 per site), and stores
  for each thread the title, tags, question, the accepted answer and up to two more top-scored answers
  (`ANSWERS_KEPT` = 3). Every document has a `site`; the metadata kept for ranking is score, views,
  accepted answer, answer count, creation date and the site (`meta/site.bin`).
- **Search.** The reply has the number of matches per site (`sites`), takes a `site` filter, and lists every
  matching document (full matches first, then partial ones; `all_words` shows only full matches). It also
  returns the words to highlight. Links use the thread's own site.
- **Links.** `strip_html` keeps the address of `<a href="http...">` links (shown as `name (address)`).
- **Interface.** Standard search-engine layout (top bar, result cards, a side panel that can be hidden, and a "View by site" switch that lists the ten sites with their match counts), logo (`branding/`), blue palette
  (`styles.css`), highlighted words and clickable links (`components/RichText.jsx`). The "How it works" tab
  is gone, and the "Add documents" page is now **Contribute** (compose / upload / paste JSON, live preview,
  index status).
- API: `GET /api/search` takes `site=<key>` and `all_words=true|false`; `size` goes up to 100 and `page` has no
  small limit.

## Project layout

The search engine (everything the viva is about) is written in **C++17**, with no
libraries except the standard library and zlib (to read `.gz` files). Every part is one
header file in `engine/`. The website (React) and the thin web API (FastAPI) are unchanged.
The API starts the C++ engine once and talks to it (see `programs/serve.h`).

```
config.h                 every setting and ranking weight in one place
engine/
  json.h                 tiny JSON reader/writer (helper)                (Member 1)
  tokenizer.h            text -> words                                  (Member 1)
  parser.h               Posts.xml -> documents.jsonl                    (Member 1)
  docstore.h             documents + ranking metadata on disk           (Member 1)
  binary_io.h            save / load packed number arrays               (Member 1)
  lexicon.h              word -> word ID                                 (Member 1)
  forward_index.h        document -> words with hit lists                (Member 1)
  postings.h             one word's posting list and its disk format     (Member 2)
  inverted_index.h       forward index -> inverted index -> barrels      (Member 2)
  barrels.h              read only the needed bytes; merge new documents (Member 2)
  lru_cache.h            least-recently-used cache (hash map + linked list) (Member 2)
  intersect.h            AND / OR of sorted lists (two pointers, galloping, heap) (Member 2)
  ranking.h              BM25 + proximity + metadata score               (Member 2)
  search.h               query processing from start to finish           (Member 2)
  trie.h                 prefix tree: autocomplete + spelling             (Member 3)
  autocomplete.h         suggestions from lexicon, word pairs, query log (Member 3)
  semantic.h             similar words with GloVe vectors                 (Member 3)
  delta_index.h          in-memory index for newly added documents       (Member 3)
  engine.h               SearchEngine: ties everything together          (Member 3)
  new_documents.h        checking and adding user documents (JSON/XML/TXT) (Member 3)
programs/
  stackatlas.cpp             the main program: one command per tool
  build_index.h          stackatlas build: the whole index with one command
  prepare_glove.h        stackatlas prepare-glove: trims GloVe to our vocabulary
  benchmark.h            stackatlas benchmark: speed and memory measurements
  inspect_index.h        stackatlas inspect: prints the lexicon / forward index / barrels (for the viva)
  serve.h                stackatlas serve: the engine side of the web API
api/main.py              FastAPI web API                                  (Member 3)
api/engine_process.py    starts "stackatlas serve" and talks to it            (Member 3)
config.py                settings of the web API only
frontend/                React app (Vite)                                 (Member 1)
tests/test_*.cpp         C++ test programs (algorithms, indexing, search; 899 checks), with a tiny fixture of real-format posts
tests/test_api.py        tests of the HTTP API (pytest)
CMakeLists.txt, build.sh, build.bat   ways to compile the engine
.github/workflows/       GitHub Actions: compiles, runs the tests and the React build on every push
data/sample/             small real sample of the dump (for tests and the online demo)
Dockerfile, render.yaml  deployment to Render's free tier
```

## Running it on your laptop

You need a **C++17 compiler** (g++ 9+, clang 10+ or Visual Studio 2019+) with **zlib**,
**Python 3.10 or newer** (for the web API) and **Node.js 20.19 or newer** (for the React app).
On Windows the easiest compiler is MSYS2: `pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-zlib`.

### 1. Build the C++ engine

```bash
./build.sh                       # Linux / macOS     (Windows: build.bat)
```

or with CMake (also works with Visual Studio):

```bash
cmake -B build && cmake --build build --config Release
```

Both put `stackatlas` (`stackatlas.exe` on Windows) and the test programs in the project folder.
Without zlib, compile with `-DSTACKATLAS_NO_ZLIB` and extract `.gz` files before building the index.

### 2. Install the website

```bash
python -m venv .venv
.venv\Scripts\activate          # Windows   (macOS/Linux: source .venv/bin/activate)
pip install -r requirements-dev.txt
cd frontend && npm install && npm run build && cd ..
```

### 3. Get the data (not in Git: it is too big)

- **Dataset:** from the 2025-12-31 release on archive.org (item `stackexchange_20251231`) download the ten files
  `cs`, `softwareengineering`, `biology`, `chemistry`, `history`, `philosophy`, `law`, `academia`, `travel` and
  `cooking` `.stackexchange.com.7z`, and extract only `Posts.xml` of each into its own folder:

  ```bash
  cd data
  for s in cs softwareengineering biology chemistry history philosophy law academia travel cooking; do
    mkdir -p dump/$s && 7z x -odump/$s $s.stackexchange.com.7z Posts.xml
  done
  ```
- **Word vectors:** download `glove.6B.zip` from https://nlp.stanford.edu/projects/glove/,
  extract it, and put `glove.6B.100d.txt` in `data/`.

### 4. Build the index (a few minutes for the ten sites)

```bash
./stackatlas build data/dump                 # all ten sites, 10,000 threads each
./stackatlas build data/dump --per-site 0    # every thread of every site (large)
./stackatlas prepare-glove data/glove.6B.100d.txt
```

To try it in seconds without the full dump, build from a sample instead:
`./stackatlas build data/sample/dump` (the ten-site sample made by `python tools/make_sample.py`, see
`data/sample/README.md`) or `./stackatlas build data/sample/Posts_sample.xml.gz --site softwareengineering`., then
`cp data/sample/glove_* index/` for semantic search.

### 5. Use it from the terminal (good for the viva)

```bash
./stackatlas search "binary search tree"
./stackatlas search "fast sorting" --semantic
./stackatlas suggest "unit te"
./stackatlas inspect word python         # lexicon entry, barrel, posting list
./stackatlas inspect doc 42              # forward index of one document
./stackatlas inspect barrels             # all barrels and their sizes
```

### 6. Start the website

```bash
uvicorn api.main:app --port 8000
```

Open http://localhost:8000 for the app, or http://localhost:8000/docs to try the API directly.
The API starts `./stackatlas serve` by itself (set `STACKATLAS_BIN` if the program is somewhere else).

While working on the React code, also run `npm run dev` inside `frontend/`. Then open
http://localhost:5173: the page reloads on every save, and `/api` calls are forwarded to port 8000.

### 7. Tests and benchmark

```bash
./test_algorithms && ./test_indexing && ./test_search   # all engine tests
python -m pytest                     # the HTTP API tests
./stackatlas benchmark                   # speed of searches, autocomplete, memory
```

## Deployment (free)

1. Push the repository to GitHub.
2. Optional, to enable semantic search online: after `stackatlas prepare-glove`, copy
   `index/glove_vectors.npy` and `index/glove_vocab.txt` into `data/sample/` and commit them.
3. On https://render.com choose **New → Blueprint**, pick the repository, and Render reads
   `render.yaml`. The Dockerfile builds the React app, compiles the C++ engine, installs Python and indexes
   `data/sample/`.

Render's free plan has 512 MB of memory and sleeps when nobody uses it, so the online
demo runs on the sample. The full-scale index is demonstrated on a laptop, as the
project description allows. Documents added online are lost when the free server restarts.

## API

| Method | Path | What it does |
|---|---|---|
| GET | `/api/search?q=&page=&size=&semantic=` | ranked results with snippets, timing and spelling correction |
| GET | `/api/autocomplete?q=` | up to 5 suggestions |
| GET | `/api/documents/{id}` | the full document |
| POST | `/api/documents` | add one document (JSON, our format or the dataset's) or a list of them |
| POST | `/api/documents/upload` | add documents from a `.json`, `.xml` (Posts.xml rows) or `.txt` file |
| POST | `/api/merge` | merge new documents into the barrels now |
| GET | `/api/stats` | index sizes, cache hits, memory, last merge |

## Data licence and attribution

All questions and answers come from
[Software Engineering Stack Exchange](https://softwareengineering.stackexchange.com) and are
licensed under [CC BY-SA](https://creativecommons.org/licenses/by-sa/4.0/). Older posts use
version 2.5 or 3.0, as recorded in each post's `ContentLicense` field. Every result links to
the original post and shows its author and licence version. The raw dump is not stored in
this repository. Only the small sample in `data/sample/` is included, with the same
attribution. GloVe vectors: Pennington, Socher & Manning (2014), Stanford NLP, Public Domain
Dedication and License.
