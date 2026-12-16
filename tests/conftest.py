"""Shared test setup for the API tests: builds a small index with the C++ engine."""

import os
import subprocess
import sys

import pytest

PROJECT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, PROJECT_DIR)

from config import STACKATLAS_BIN  # noqa: E402

FIXTURE = os.path.join(PROJECT_DIR, "tests", "fixtures", "mini_posts.xml")


@pytest.fixture
def index_dir(tmp_path):
    """A freshly built mini index."""
    subprocess.run([STACKATLAS_BIN, "build", FIXTURE, "--index-dir", str(tmp_path), "--barrels", "4"],
                   check=True, capture_output=True)
    return str(tmp_path)
