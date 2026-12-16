"""
engine_process.py - starts the C++ search engine and talks to it.

Owner: Member 3 - Muhammad Asadullah

The engine is the program `stackatlas` (written in C++).  We start it ONCE with
`stackatlas serve`, and it keeps running.  For every request we write one JSON
line to its input and read one JSON line back (see programs/serve.h):

    -> {"command": "search", "q": "binary tree", "page": 1, "size": 10, "semantic": false}
    <- {"ok": true, "result": {...}}
"""

import json
import os
import subprocess
import tempfile
import threading


class EngineError(Exception):
    """An error reported by the engine, with the HTTP status to use (400, 404 ...)."""

    def __init__(self, status, message):
        super().__init__(message)
        self.status = status


class EngineProcess:
    def __init__(self, binary, index_dir):
        if not os.path.exists(binary):
            raise RuntimeError(f"The C++ engine was not found at {binary}. Build it first (see README).")
        self.process = subprocess.Popen([binary, "serve", "--index-dir", index_dir],
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        text=True, encoding="utf-8", errors="replace", bufsize=1)
        self.lock = threading.Lock()      # one request at a time through the pipe
        ready = self.process.stdout.readline()
        if not ready:
            raise RuntimeError("The C++ engine stopped while starting (is the index built?)")

    def call(self, command, **arguments):
        """Send one command and return its result (or raise EngineError)."""
        request = json.dumps({"command": command, **arguments}, ensure_ascii=False)
        with self.lock:
            self.process.stdin.write(request + "\n")
            self.process.stdin.flush()
            line = self.process.stdout.readline()
        if not line:
            raise EngineError(500, "The C++ engine stopped")
        reply = json.loads(line)
        if not reply["ok"]:
            raise EngineError(reply.get("status", 500), reply.get("error", "Engine error"))
        return reply["result"]

    def upload(self, filename, content):
        """The engine reads uploaded files from disk, so save the upload to a temporary file first."""
        handle, path = tempfile.mkstemp(suffix="_" + os.path.basename(filename or "upload"))
        try:
            with os.fdopen(handle, "wb") as f:
                f.write(content)
            return self.call("upload", filename=filename or "", path=path)
        finally:
            os.remove(path)

    def close(self):
        self.process.stdin.close()
        self.process.wait(timeout=10)
