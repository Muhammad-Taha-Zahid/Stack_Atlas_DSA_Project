"""
engine.py - Python wrapper around the C++ build_index program.

Input : the build_index binary, an index directory (lexicon.txt, barrels, ...) and docs.tsv
Output: search results as plain Python dicts (docID, title, site, score, ...)
How   : the C++ binary does all the index work. This module only
        (1) tokenizes the query with the same rule as the C++ tokenizer,
        (2) runs `build_index --lookup <word>` for each word and parses the posting list,
        (3) runs `build_index --query "<words>"` to get the barrel / byte statistics,
        (4) intersects the posting lists (AND), scores documents by hit field and
            looks the titles and metadata up in docs.tsv.
Complexity: O(W) subprocess calls for W query words, plus a merge of the W docID sets,
        O(total postings). docs.tsv is read once at start up (memory O(number of docs)).
"""
import os
import re
import subprocess
from pathlib import Path

TOKEN_RE = re.compile(r"[a-z0-9]+")           # same rule as cpp/src/tokenizer.cpp
ROOT = Path(__file__).resolve().parents[2]    # repository root

# A title or tag hit says more about a document than a hit deep inside an answer.
FIELD_WEIGHT = {"title": 5, "tag": 4, "question": 2, "answer": 1, "code": 1}

_DOC_LINE = re.compile(r"^\s+doc (\d+):(.*)$")
_HIT = re.compile(r"\((\w+),(\d+)\)")
_HEADER = re.compile(r'^"(.+)" \(wordID (\d+), barrel (\d+)\) is in (\d+) documents:')
_STATS = re.compile(
    r"barrels opened: (\d+) \((\d+) short, (\d+) full\), bytes read: (\d+) \((\d+) short, (\d+) full\)")


class EngineError(RuntimeError):
    """The C++ program is missing or failed."""


def tokenize(text):
    """Lowercase alphanumeric tokens, no duplicates, order kept."""
    seen, out = set(), []
    for tok in TOKEN_RE.findall(text.lower()):
        if tok not in seen:
            seen.add(tok)
            out.append(tok)
    return out


def _unescape(s):
    """Inverse of escape_field in prepare_data.py."""
    out, i = [], 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s):
            out.append({"t": "\t", "n": "\n", "r": "\r", "\\": "\\"}.get(s[i + 1], s[i + 1]))
            i += 2
        else:
            out.append(s[i])
            i += 1
    return "".join(out)


class Engine:
    def __init__(self, binary=None, index_dir=None, docs_path=None):
        self.binary = Path(binary or os.environ.get("STACKATLAS_BIN", ROOT / "cpp/build/build_index"))
        self.index_dir = Path(index_dir or os.environ.get("STACKATLAS_INDEX", ROOT / "output"))
        self.docs_path = Path(docs_path or os.environ.get("STACKATLAS_DOCS", ROOT / "output/docs.tsv"))
        self.docs = self._load_docs()

    # ------------------------------------------------------------------ docs.tsv
    def _load_docs(self):
        docs = {}
        if not self.docs_path.exists():
            return docs
        with open(self.docs_path, encoding="utf-8") as f:
            next(f, None)                                    # header line
            for line in f:
                c = line.rstrip("\n").split("\t")
                if len(c) < 12:
                    continue
                docs[int(c[0])] = {
                    "docID": int(c[0]), "site": c[1], "score": int(c[2]),
                    "viewCount": int(c[3]), "answerCount": int(c[4]),
                    "hasAccepted": c[5] == "1", "creationDate": c[6],
                    "title": _unescape(c[7]), "tags": c[8].split(),
                    "snippet": _unescape(c[9])[:200],
                }
        return docs

    # --------------------------------------------------------------- C++ calls
    def _run(self, *args):
        if not self.binary.exists():
            raise EngineError(f"build_index not found at {self.binary}; build the C++ part first")
        proc = subprocess.run([str(self.binary), "--out", str(self.index_dir), *args],
                              capture_output=True, text=True, timeout=30)
        if proc.returncode != 0:
            raise EngineError(proc.stderr.strip() or "build_index failed")
        return proc.stdout

    def lookup(self, word):
        """Posting list of one word: None if it is not in the lexicon, else a list of
        {"docID", "hits": [{"field", "position"}]}."""
        out = self._run("--lookup", word)
        lines = out.splitlines()
        if not lines or not _HEADER.match(lines[0]):
            return None if "not in the lexicon" in out else []
        postings = []
        for line in lines[1:]:
            m = _DOC_LINE.match(line)
            if m:
                hits = [{"field": f, "position": int(p)} for f, p in _HIT.findall(m.group(2))]
                postings.append({"docID": int(m.group(1)), "hits": hits})
        return postings

    def query_stats(self, words):
        """What the selective loader read from disk for these words."""
        out = self._run("--query", " ".join(words))
        stats = {"tier": None, "commonDocs": None, "barrelsOpened": 0, "bytesRead": 0}
        m = re.search(r"tier used: (\w+), (\d+) documents contain all the words", out)
        if m:
            stats["tier"], stats["commonDocs"] = m.group(1), int(m.group(2))
        m = _STATS.search(out)
        if m:
            stats.update(barrelsOpened=int(m.group(1)), shortBarrels=int(m.group(2)),
                         fullBarrels=int(m.group(3)), bytesRead=int(m.group(4)),
                         shortBytes=int(m.group(5)), fullBytes=int(m.group(6)))
        return stats

    # ------------------------------------------------------------------ search
    def search(self, query, limit=10, offset=0):
        words = tokenize(query)
        lists, unknown = {}, []
        for w in words:
            postings = self.lookup(w)
            if postings is None:
                unknown.append(w)          # ignored, like BarrelLoader does
            else:
                lists[w] = {p["docID"]: p["hits"] for p in postings}

        results = []
        if lists:
            common = set.intersection(*(set(d) for d in lists.values()))
            for doc_id in common:
                score = sum(FIELD_WEIGHT.get(h["field"], 1)
                            for d in lists.values() for h in d[doc_id])
                info = dict(self.docs.get(doc_id, {"docID": doc_id}))
                info["rank"] = score
                info["matchedFields"] = sorted({h["field"] for d in lists.values() for h in d[doc_id]})
                results.append(info)
            results.sort(key=lambda r: (-r["rank"], r["docID"]))

        stats = self.query_stats([w for w in words if w in lists]) if lists else None
        return {
            "query": query, "words": words, "unknownWords": unknown,
            "total": len(results), "offset": offset, "limit": limit,
            "results": results[offset:offset + limit], "stats": stats,
        }