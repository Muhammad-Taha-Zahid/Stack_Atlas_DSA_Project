"""
engine.py - Python wrapper around the C++ build_index program.
"""
import math
import os
import re
import subprocess
import threading
from datetime import date as _date
from collections import Counter
from pathlib import Path

TOKEN_RE = re.compile(r"[a-z0-9]+")
ROOT = Path(__file__).resolve().parents[2]

FIELD_WEIGHT = {"title": 5, "tag": 4, "question": 2, "answer": 1, "code": 1}
SYNONYM_WEIGHT = 0.5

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


def _escape(s):
    return s.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")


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


def _metadata_multiplier(info, max_year=2026):
    """Applies score, views, accepted answer, and creation date multipliers."""
    mult = 1.0
    score = info.get("score", 0)
    views = info.get("viewCount", 0)
    if score > 0:
        mult += 0.15 * math.log(1.0 + score)
    if views > 0:
        mult += 0.08 * math.log10(1.0 + views)
    if info.get("hasAccepted"):
        mult += 0.25
    cdate = info.get("creationDate", "")
    if len(cdate) >= 4 and cdate[:4].isdigit():
        age = max(0, max_year - int(cdate[:4]))
        mult += 0.20 / (1.0 + age)
    return mult


class Engine:
    def __init__(self, binary=None, index_dir=None, docs_path=None):
        self.binary = Path(binary or os.environ.get("STACKATLAS_BIN", ROOT / "cpp/build/build_index"))
        self.index_dir = Path(index_dir or os.environ.get("STACKATLAS_INDEX", ROOT / "output"))
        self.docs_path = Path(docs_path or os.environ.get("STACKATLAS_DOCS", ROOT / "output/docs.tsv"))
        self.docs = self._load_docs()
        self.glove = Path(os.environ.get("STACKATLAS_GLOVE", ROOT / "data/glove/glove.6B.100d.txt"))
        self.history = Counter()
        self._server = None
        self._server_stamp = None
        self._lock = threading.Lock()

    def _load_docs(self):
        docs = {}
        if not self.docs_path.exists():
            return docs
        with open(self.docs_path, encoding="utf-8") as f:
            next(f, None)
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

    def _ask(self, command, text):
        if not self.binary.exists():
            raise EngineError(f"build_index not found at {self.binary}; build the C++ part first")
        lexicon = self.index_dir / "lexicon.txt"
        if not lexicon.exists():
            raise EngineError(f"no index in {self.index_dir}")
        text = text.replace("\t", " ").replace("\r", " ").replace("\n", " ")
        with self._lock:
            stamp = lexicon.stat().st_mtime_ns
            if self._server is None or self._server.poll() is not None or stamp != self._server_stamp:
                if self._server is not None:
                    self._server.kill()
                args = [str(self.binary), "--out", str(self.index_dir), "--serve"]
                if self.glove.exists():
                    args += ["--glove", str(self.glove)]
                self._server = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                                text=True, encoding="utf-8")
                self._server_stamp = stamp
            self._server.stdin.write(f"{command}\t{text}\n")
            self._server.stdin.flush()
            out = []
            while True:
                line = self._server.stdout.readline()
                if not line:
                    raise EngineError("build_index --serve stopped unexpectedly")
                if line.rstrip("\n") == ".":
                    break
                out.append(line)
        out = "".join(out)
        if out.startswith("error: "):
            raise EngineError(out.strip())
        return out

    def ingest_json(self, json_path):
        res = self._ask("add_json", str(json_path)).strip()
        self._ask("merge_delta", "")
        return res

    def ingest_txt(self, txt_path):
        res = self._ask("add_txt", str(txt_path)).strip()
        self._ask("merge_delta", "")
        return res

    def ingest_manual(self, title, tags="", question="", answer="", code="",
                      score=0, views=0, accepted=False, date=_date.today().isoformat(), merge=True):
        payload = "|".join([
            title.replace("|", " "),
            tags.replace("|", " "),
            question.replace("|", " "),
            answer.replace("|", " "),
            code.replace("|", " "),
            str(int(score)),
            str(int(views)),
            "1" if accepted else "0",
            date,
        ])
        res = self._ask("add_doc", payload).strip()
        if merge:
            self._ask("merge_delta", "")
        return res

    def add_documents(self, items, date=_date.today().isoformat()):
        """Add documents (dicts with title, site, tags, body) through the C++ delta barrel.
        Keeps the metadata in self.docs and docs.tsv, so titles are not blank, even after a restart."""
        ids, rows = [], []
        for it in items:
            title = str(it.get("title") or "").strip()
            tags = it.get("tags") or []
            tags = " ".join(tags) if isinstance(tags, list) else str(tags)
            question = str(it.get("body") or it.get("question") or "")
            answer, code = str(it.get("answer") or ""), str(it.get("code") or "")
            site = str(it.get("site") or "uploaded").strip() or "uploaded"
            res = self.ingest_manual(title or "Untitled", tags, question, answer, code,
                                     date=date, merge=False)
            m = re.search(r"docID (\d+)", res)
            if not m:
                raise EngineError(res or "document was not added")
            doc_id = int(m.group(1))
            ids.append(doc_id)
            self.docs[doc_id] = {"docID": doc_id, "site": site, "score": 0, "viewCount": 0,
                                 "answerCount": 0, "hasAccepted": False, "creationDate": date,
                                 "title": title or "Untitled", "tags": tags.split(),
                                 "snippet": question[:200]}
            rows.append("\t".join([str(doc_id), site, "0", "0", "0", "0", date, _escape(title or "Untitled"),
                                   _escape(tags), _escape(question), _escape(answer), _escape(code)]))
        if self.docs_path.exists():
            with open(self.docs_path, "rb+") as f:      # make sure we start on a new line
                f.seek(0, 2)
                needs_nl = f.tell() > 0 and (f.seek(-1, 2) or f.read(1)) != b"\n"
            with open(self.docs_path, "a", encoding="utf-8", newline="\n") as f:
                f.write(("\n" if needs_nl else "") + "\n".join(rows) + "\n")
        self._ask("merge_delta", "")
        return ids

    def suggest(self, text, limit=5):
        typed = text.lower().lstrip()
        if not typed:
            return []
        past = [q for q, _ in self.history.most_common() if q.startswith(typed) and q != typed]
        words = self._ask("suggest", typed).splitlines()
        return list(dict.fromkeys(past[:2] + words))[:limit]

    def similar(self, text):
        out = {}
        for line in self._ask("similar", text).splitlines():
            word, other, sim = line.split("\t")
            out.setdefault(word, []).append((other, float(sim)))
        return out

    def lookup(self, word):
        out = self._ask("lookup", word)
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
        out = self._ask("query", " ".join(words))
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

    def search(self, query, limit=10, offset=0, semantic=False):
        words = tokenize(query)
        expansions = self.similar(" ".join(words)) if semantic and words else {}

        slots, unknown, exact_words = [], [], []
        for w in words:
            matches = {}
            for term, weight in [(w, 1.0)] + [(t, SYNONYM_WEIGHT * sim)
                                              for t, sim in expansions.get(w, [])]:
                postings = self.lookup(term)
                if postings is None:
                    continue
                if term == w:
                    exact_words.append(w)
                for p in postings:
                    score = weight * sum(FIELD_WEIGHT.get(h["field"], 1) for h in p["hits"])
                    old_score, fields, exact = matches.get(p["docID"], (0, set(), False))
                    matches[p["docID"]] = (max(score, old_score),
                                           fields | {h["field"] for h in p["hits"]},
                                           exact or term == w)
            if matches:
                slots.append(matches)
            else:
                unknown.append(w)

        results = []
        if slots:
            for doc_id in set.intersection(*(set(m) for m in slots)):
                info = dict(self.docs.get(doc_id, {"docID": doc_id}))
                base_score = sum(m[doc_id][0] for m in slots)
                info["rank"] = round(base_score * _metadata_multiplier(info), 3)
                info["exactWords"] = sum(m[doc_id][2] for m in slots)
                info["matchedFields"] = sorted(set().union(*(m[doc_id][1] for m in slots)))
                results.append(info)
            results.sort(key=lambda r: (-r["exactWords"], -r["rank"], r["docID"]))
            if results and offset == 0:
                self.history[" ".join(words)] += 1

        stats = self.query_stats(exact_words) if exact_words else None
        return {
            "query": query, "words": words, "unknownWords": unknown,
            "expansions": {w: [t for t, _ in v] for w, v in expansions.items()},
            "total": len(results), "offset": offset, "limit": limit,
            "results": results[offset:offset + limit], "stats": stats,
        }
