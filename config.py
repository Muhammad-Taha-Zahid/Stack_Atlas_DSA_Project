"""
config.py - settings of the WEB API (api/main.py).

All settings of the search engine itself (ranking weights, barrels, ...)
are in config.h, because the engine is written in C++.
"""

import os

# PROJECT_DIR is the folder that contains this file.
PROJECT_DIR = os.path.dirname(os.path.abspath(__file__))

# Everything the engine builds (lexicon, forward index, barrels, ...) goes into index/.
INDEX_DIR = os.environ.get("SE_INDEX_DIR", os.path.join(PROJECT_DIR, "index"))

# The compiled C++ engine (see README: "Build the C++ engine").
STACKATLAS_BIN = os.environ.get("STACKATLAS_BIN", os.path.join(PROJECT_DIR, "stackatlas.exe" if os.name == "nt" else "stackatlas"))

MAX_UPLOAD_BYTES = 2 * 1024 * 1024
MAX_RESULTS_PER_PAGE = 100
