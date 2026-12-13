"""Tests for the FastAPI wrapper. They need the C++ binary and a built index of the sample
data; if those are missing the tests are skipped. Set STACKATLAS_BIN / STACKATLAS_INDEX /
STACKATLAS_DOCS to point at them."""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from api.engine import Engine, tokenize          # noqa: E402

E = Engine()
pytestmark = pytest.mark.skipif(
    not (E.binary.exists() and (E.index_dir / "lexicon.txt").exists()),
    reason="build_index or index not found")


def client():
    from fastapi.testclient import TestClient
    from api.main import app
    return TestClient(app)


def test_tokenize_matches_cpp_rule():
    assert tokenize("Binary-Search, TREE! binary") == ["binary", "search", "tree"]


def test_lookup_parses_postings():
    postings = E.lookup("quicksort")
    assert [p["docID"] for p in postings] == [33, 64, 65]
    assert {"field": "title", "position": 2} in postings[0]["hits"]


def test_unknown_word_is_none():
    assert E.lookup("zzzzqqqq") is None


def test_search_and_semantics_and_stats():
    r = E.search("binary search tree")
    assert r["total"] == 2
    assert r["stats"]["commonDocs"] == 2 and r["stats"]["barrelsOpened"] >= 1
    assert all("title" in x for x in r["results"])


def test_unknown_word_ignored_in_search():
    r = E.search("quicksort zzzzqqqq")
    assert r["unknownWords"] == ["zzzzqqqq"] and r["total"] == 3


def test_http_endpoints():
    c = client()
    assert c.get("/health").json()["status"] == "ok"
    assert c.get("/search", params={"q": "quicksort", "limit": 2, "semantic": False}).json()["total"] == 3
    assert c.get("/search", params={"q": "!!!"}).status_code == 400
    assert c.get("/lookup/zzzzqqqq").status_code == 404
    assert c.get("/doc/33").status_code == 200

def test_suggest_completes_last_word():
    got = E.suggest("binary sea")
    assert "binary search" in got and len(got) <= 5


def test_suggest_endpoint():
    c = client()
    assert c.get("/suggest", params={"q": "quick"}).json()["suggestions"]
    assert c.get("/suggest", params={"q": ""}).json()["suggestions"] == []


def test_similar_word_finds_documents(tmp_path):
    glove = tmp_path / "vectors.txt"          # tiny made-up vectors, not real GloVe
    glove.write_text("fastsort 1 0\nquicksort 0.9 0.1\nbread 0 1\n")
    engine = Engine()
    engine.glove = glove
    assert engine.search("fastsort")["total"] == 0
    r = engine.search("fastsort", semantic=True)
    assert r["total"] == 3 and r["expansions"] == {"fastsort": ["quicksort"]}
