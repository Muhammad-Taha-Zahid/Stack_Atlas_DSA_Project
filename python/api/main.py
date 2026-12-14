"""
main.py - FastAPI app for StackAtlas (the HTTP face of the C++ search engine).

Run   : cd python && uvicorn api.main:app --reload      (docs at http://127.0.0.1:8000/docs)
Env   : STACKATLAS_BIN, STACKATLAS_INDEX, STACKATLAS_DOCS override the default paths.
"""
from contextlib import asynccontextmanager
from functools import lru_cache

from fastapi import FastAPI, HTTPException, Query
from pydantic import BaseModel, Field
from fastapi.middleware.cors import CORSMiddleware

from .engine import Engine, EngineError, tokenize

@asynccontextmanager
async def lifespan(_app):
    try:
        get_engine().suggest("a")      # load lexicon, trie and vectors before the first keystroke
    except EngineError:
        pass                           # /health reports what is missing
    yield


app = FastAPI(title="StackAtlas API", version="0.1", lifespan=lifespan,
              description="Search over Stack Exchange threads using our own C++ barrel index.")
# the React UI (later deliverable) runs on another port during development
app.add_middleware(CORSMiddleware, allow_origins=['https://ui-gamma-flax.vercel.app', 'http://localhost:5173'], allow_methods=["GET", "POST", "OPTIONS"], allow_headers=["*"])


class NewDoc(BaseModel):
    title: str = Field(..., min_length=1, max_length=300)
    site: str = ""
    tags: list[str] = []
    body: str = Field("", max_length=200_000)


@lru_cache(maxsize=1)
def get_engine():
    return Engine()


@app.get("/health")
def health():
    e = get_engine()
    return {"status": "ok", "binaryFound": e.binary.exists(),
            "indexFound": (e.index_dir / "lexicon.txt").exists(), "documents": len(e.docs)}


@app.get("/search")
def search(q: str = Query(..., min_length=1, description="query words"),
           limit: int = Query(10, ge=1, le=100), offset: int = Query(0, ge=0),
           semantic: bool = Query(True, description="also match words with a similar meaning")):
    if not tokenize(q):
        raise HTTPException(400, "query has no searchable words")
    try:
        return get_engine().search(q, limit, offset, semantic)
    except EngineError as err:
        raise HTTPException(500, str(err))


@app.get("/suggest")
def suggest(q: str = Query("", max_length=200, description="what the user has typed so far")):
    try:
        return {"suggestions": get_engine().suggest(q)}
    except EngineError as err:
        raise HTTPException(500, str(err))


@app.post("/add")
def add(docs: list[NewDoc]):
    if not docs or len(docs) > 500:
        raise HTTPException(400, "send between 1 and 500 documents")
    try:
        ids = get_engine().add_documents([d.model_dump() for d in docs])
    except EngineError as err:
        raise HTTPException(500, str(err))
    return {"added": len(ids), "docIDs": ids}


@app.get("/lookup/{word}")
def lookup(word: str):
    tokens = tokenize(word)
    if not tokens:
        raise HTTPException(400, "not a searchable word")
    try:
        postings = get_engine().lookup(tokens[0])
    except EngineError as err:
        raise HTTPException(500, str(err))
    if postings is None:
        raise HTTPException(404, f'"{tokens[0]}" is not in the lexicon')
    return {"word": tokens[0], "documents": len(postings), "postings": postings}


@app.get("/doc/{doc_id}")
def doc(doc_id: int):
    d = get_engine().docs.get(doc_id)
    if d is None:
        raise HTTPException(404, "no such document")
    return d