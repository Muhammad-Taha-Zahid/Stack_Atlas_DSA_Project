"""The web API (FastAPI -> C++ engine).  Needs: pip install -r requirements-dev.txt and a built ./stackatlas"""

import json

import pytest

pytest.importorskip("fastapi")
pytest.importorskip("httpx")
from fastapi.testclient import TestClient


@pytest.fixture
def client(index_dir):
    import api.main as main
    main.INDEX_DIR = index_dir
    with TestClient(main.app) as test_client:
        yield test_client


def test_search_endpoint(client):
    data = client.get("/api/search", params={"q": "git rebase"}).json()
    assert data["results"][0]["title"] == "Git merge vs rebase for feature branches"
    assert "took_ms" in data


def test_autocomplete_endpoint(client):
    data = client.get("/api/autocomplete", params={"q": "da"}).json()
    assert data["suggestions"] and data["took_ms"] < 100


def test_add_and_find_document(client):
    response = client.post("/api/documents", json={"title": "Zebra striping tables",
                                                   "body": "How do I zebra stripe an HTML table?"})
    assert response.status_code == 200
    doc_id = response.json()["added"][0]["doc_id"]
    found = client.get("/api/search", params={"q": "zebra"}).json()
    assert found["results"][0]["doc_id"] == doc_id
    assert client.get(f"/api/documents/{doc_id}").json()["title"] == "Zebra striping tables"


def test_upload_and_errors(client):
    files = {"file": ("docs.json", json.dumps([{"title": "Kangaroo sorting"}]), "application/json")}
    assert client.post("/api/documents/upload", files=files).status_code == 200
    bad = {"file": ("x.pdf", b"%PDF", "application/pdf")}
    assert client.post("/api/documents/upload", files=bad).status_code == 400
    assert client.post("/api/documents", json={"title": "", "body": ""}).status_code == 400
    assert client.get("/api/documents/99999").status_code == 404


def test_stats_and_merge(client):
    client.post("/api/documents", json={"title": "Merge me please"})
    assert client.post("/api/merge").json()["started"] is True
    assert client.get("/api/stats").json()["documents"] == 9


def test_explain_endpoint(client):
    data = client.get("/api/explain", params={"q": "git rebase qqqxyz"}).json()
    assert data["num_barrels"] >= 1
    words = {w["word"]: w for w in data["words"]}
    assert words["git"]["word_id"] >= 0 and words["git"]["postings"] > 0
    assert 0 <= words["git"]["barrel"] < data["num_barrels"]
    assert words["qqqxyz"]["word_id"] == -1 and words["qqqxyz"]["postings"] == 0
    assert data["top"] and data["top"][0]["title"] and "score" in data["top"][0]
    assert "full_matches" in data
    # replaying a query must not be written to the query history
    before = client.get("/api/stats").json()["logged_queries"]
    client.get("/api/explain", params={"q": "git rebase"})
    assert client.get("/api/stats").json()["logged_queries"] == before
