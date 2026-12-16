"""
main.py - the web API (FastAPI).  It is a thin layer: every endpoint just
asks the C++ search engine (the `stackatlas serve` program, see
engine_process.py) and returns its answer as JSON.

Owner: Member 3 - Muhammad Asadullah

Run it (from the project folder):
    uvicorn api.main:app --port 8000
Then open http://localhost:8000 (the React app) or http://localhost:8000/docs
(FastAPI's automatic page for trying every endpoint).

Endpoints:
    GET  /api/search?q=...&page=1&size=10&semantic=false&all_words=false&site=cs
    GET  /api/autocomplete?q=...
    GET  /api/documents/{doc_id}         full text of one document
    POST /api/documents                  add one document (JSON) or a list of them
    POST /api/documents/upload           add documents from a .json, .xml or .txt file
    POST /api/merge                      merge new documents into the barrels now
    GET  /api/stats                      numbers for the Contribute page and the home page (threads per site)
    GET  /api/explain?q=...              word IDs, barrels and list lengths of a query
"""

import os
import sys
from contextlib import asynccontextmanager
from typing import Any, Dict, List, Union

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from fastapi import Body, FastAPI, File, HTTPException, Query, UploadFile
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles

from config import INDEX_DIR, MAX_UPLOAD_BYTES, PROJECT_DIR, MAX_RESULTS_PER_PAGE, STACKATLAS_BIN
from api.engine_process import EngineError, EngineProcess

FRONTEND_DIR = os.path.join(PROJECT_DIR, "frontend", "dist")
engine = None


@asynccontextmanager
async def lifespan(app):
    """Start the C++ engine once, when the server starts."""
    global engine
    if not os.path.exists(os.path.join(INDEX_DIR, "barrels", "manifest.json")):
        raise RuntimeError(f"No index found in {INDEX_DIR}. "
                           "Run: ./stackatlas build data/dump")
    engine = EngineProcess(STACKATLAS_BIN, INDEX_DIR)
    yield
    engine.close()


def ask(command, **arguments):
    """Call the engine; its errors become HTTP errors (400 bad document, 404 not found ...)."""
    try:
        return engine.call(command, **arguments)
    except EngineError as error:
        raise HTTPException(error.status, str(error))


app = FastAPI(title="StackAtlas: Stack Exchange search", lifespan=lifespan)
# Allows the React development server (another port) to call the API.
app.add_middleware(CORSMiddleware, allow_origins=["*"], allow_methods=["*"], allow_headers=["*"])


# A document is a JSON object in our format ({"title", "body", "tags", "answers"})
# or in the dataset's format ({"Title", "Body", "Tags", "Score", ...});
# the engine (engine/new_documents.h) checks it and explains any problem.
EXAMPLE = {"title": "How do I version a REST API?", "tags": ["rest", "api-design"],
           "body": "Should the version go in the URL or in a header?"}


@app.get("/api/search")
def search(q: str = Query(..., max_length=500),
           page: int = Query(1, ge=1, le=100000),
           size: int = Query(10, ge=1, le=MAX_RESULTS_PER_PAGE),
           semantic: bool = False,
           all_words: bool = False,
           site: str = Query("", max_length=40, pattern="^[a-z]*$")):
    return ask("search", q=q, page=page, size=size, semantic=semantic, all_words=all_words, site=site)


@app.get("/api/autocomplete")
def autocomplete(q: str = Query("", max_length=200)):
    return ask("suggest", q=q)


@app.get("/api/documents/{doc_id}")
def get_document(doc_id: int):
    return ask("document", doc_id=doc_id)


@app.post("/api/documents")
def add_documents(documents: Union[Dict[str, Any], List[Dict[str, Any]]] = Body(
        ..., examples=[EXAMPLE])):
    return ask("add", documents=documents)


@app.post("/api/documents/upload")
def upload_documents(file: UploadFile = File(...)):
    content = file.file.read(MAX_UPLOAD_BYTES + 1)
    if len(content) > MAX_UPLOAD_BYTES:
        raise HTTPException(413, f"File too large (max {MAX_UPLOAD_BYTES // 1024 // 1024} MB)")
    try:
        return engine.upload(file.filename, content)
    except EngineError as error:
        raise HTTPException(error.status, str(error))


@app.post("/api/merge")
def merge():
    return ask("merge")


@app.get("/api/stats")
def stats():
    return ask("stats")


@app.get("/api/explain")
def explain(q: str = Query("", max_length=500)):
    return ask("explain", q=q)


# ---- the React app (after `npm run build` in frontend/) ----------------------------
if os.path.isdir(FRONTEND_DIR):
    app.mount("/assets", StaticFiles(directory=os.path.join(FRONTEND_DIR, "assets")), name="assets")

    @app.get("/{path:path}", include_in_schema=False)
    def frontend(path: str):
        file_path = os.path.join(FRONTEND_DIR, path)
        if path and os.path.isfile(file_path) and os.path.realpath(file_path).startswith(
                os.path.realpath(FRONTEND_DIR)):
            return FileResponse(file_path)
        return FileResponse(os.path.join(FRONTEND_DIR, "index.html"))
