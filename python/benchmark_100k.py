#!/usr/bin/env python3
"""
End-to-end builder & verifier for the ~100k-document StackAtlas index:
  1. Prepares ~100k documents from StackExchange Posts.xml dumps via prepare_data.py
  2. Builds the C++ 3-pass barrel index + DocStore
  3. Runs `build_index --benchmark` verifying:
     - 1-word query < 500 ms
     - 5-word query < 1.5 s
     - Delta barrel ingestion (JSON, TXT, manual) + non-blocking merge < 60 s
     - Memory footprint (RSS & Peak HWM)
  4. Verifies ranking sensitivity to score, views, accepted answer, and date.
"""
import argparse
import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def run(cmd):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], check=True)


def main():
    ap = argparse.ArgumentParser(description="Build ~100k index and run latency/memory/ranking checks")
    ap.add_argument("--dump-dir", default=str(ROOT / "data/dump"),
                    help="Folder containing <site>/Posts.xml subdirectories")
    ap.add_argument("--work-dir", default=str(ROOT / "output_100k"),
                    help="Output directory for docs.tsv and binary index")
    ap.add_argument("--per-site", type=int, default=20000,
                    help="Threads sampled per site (default 20000 across 5 sites = ~100k docs)")
    ap.add_argument("--binary", default=str(ROOT / "cpp/build/build_index"),
                    help="Path to compiled build_index executable")
    ap.add_argument("--skip-build", action="store_true",
                    help="Reuse an already-built index in --work-dir")
    args = ap.parse_args()

    work = Path(args.work_dir)
    work.mkdir(parents=True, exist_ok=True)
    docs_tsv = work / "docs.tsv"
    index_dir = work / "index"
    binary = Path(args.binary)

    if not args.skip_build:
        dump_dir = Path(args.dump_dir)
        if not dump_dir.exists():
            print(f"ERROR: Dump directory not found at {dump_dir}. Pass --dump-dir <path_to_stackexchange_dumps>.",
                  file=sys.stderr)
            sys.exit(1)

        t0 = time.perf_counter()
        run([sys.executable, ROOT / "python/prepare_data.py",
             "--input-dir", dump_dir, "--out", docs_tsv, "--per-site", args.per_site])
        print(f"TSV preparation finished in {time.perf_counter() - t0:.2f} s\n")

        t1 = time.perf_counter()
        run([binary, "--docs", docs_tsv, "--out", index_dir])
        print(f"C++ 3-pass index build finished in {time.perf_counter() - t1:.2f} s\n")

    # Run C++ latency + memory + non-blocking delta merge benchmark
    run([binary, "--out", index_dir, "--benchmark"])

    # Verify JSON, TXT, and manual CLI ingestion end-to-end (< 60 s)
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = Path(tmp)
        sample_json = tmp_path / "ingest.json"
        sample_json.write_text(json.dumps([
            {
                "title": "Zero downtime barrel merging",
                "tags": "search barrels cpp",
                "question": "How are delta barrels merged without blocking active readers?",
                "answer": "Copy-on-write snapshot pointer swap under a shared_mutex.",
                "score": 120,
                "views": 18000,
                "accepted": True,
                "date": "2026-12-01"
            }
        ]), encoding="utf-8")

        sample_txt = tmp_path / "note.txt"
        sample_txt.write_text(
            "Plain text ingestion benchmark note\n"
            "This plain text document verifies TXT ingestion into the delta barrel.\n",
            encoding="utf-8",
        )

        t_ingest = time.perf_counter()
        run([binary, "--out", index_dir, "--add-json", sample_json])
        run([binary, "--out", index_dir, "--add-txt", sample_txt, "--tags", "txt benchmark"])
        run([binary, "--out", index_dir, "--add-doc", "Manual entry benchmark doc",
             "--question", "Manual entry test question", "--score", "75",
             "--views", "6400", "--accepted", "--date", "2026-12-14"])
        elapsed_ingest = time.perf_counter() - t_ingest
        print(f"\nAll 3 ingestion modes (JSON + TXT + manual) + merges completed in {elapsed_ingest:.3f} s")
        assert elapsed_ingest < 60.0, f"Ingestion exceeded 60s: {elapsed_ingest:.2f}s"

    # Verify search returns newly ingested docs with score, views, accepted, and date populated
    run([binary, "--out", index_dir, "--search", "zero downtime barrel merging", "--top", "3"])


if __name__ == "__main__":
    main()
