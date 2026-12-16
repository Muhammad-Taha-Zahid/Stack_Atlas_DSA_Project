#!/usr/bin/env python3
"""make_sample.py - make a small multi-site sample from the real Stack Exchange dumps.

Reads   data/dump/<site>/Posts.xml          (the ten sites, as extracted from the .7z files)
Writes  data/sample/dump/<site>/Posts.xml.gz

For every site it keeps the best-scored questions that have an answer (default 250) and, for each,
the accepted answer plus up to two more top-scored answers: exactly the threads the engine would
index.  The rows are copied unchanged (same attributes, same licence), so attribution stays intact.
Only the Python standard library is used.

    python tools/make_sample.py                         # 250 threads per site
    python tools/make_sample.py --per-site 400
    python tools/make_sample.py --dumps D:/dump --out data/sample/dump

Then build and check:   ./stackatlas build data/sample/dump
"""
import argparse
import gzip
import os
import re
import sys

SITES = ["cs", "softwareengineering", "biology", "chemistry", "history",
         "philosophy", "law", "academia", "travel", "cooking"]
ANSWERS_KEPT = 3          # accepted answer + the two best others (same as the engine)

ROW = re.compile(r'^\s*<row\b')


def attr(line, name):
    m = re.search(r'\b' + name + r'="([^"]*)"', line)
    return m.group(1) if m else ""


def number(text):
    try:
        return int(text)
    except ValueError:
        return 0


def rows(path):
    """Yield every <row .../> line of a Posts.xml (the dump has one row per line)."""
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rt", encoding="utf-8", errors="replace") as handle:
        for line in handle:
            if ROW.match(line):
                yield line.rstrip("\r\n")


def make_site(source, target, per_site):
    # pass 1: remember the light facts of every question
    questions = []
    for line in rows(source):
        if attr(line, "PostTypeId") != "1":
            continue
        answered = attr(line, "AcceptedAnswerId") != "" or number(attr(line, "AnswerCount")) > 0
        if answered:
            questions.append((-number(attr(line, "Score")), -number(attr(line, "ViewCount")),
                              number(attr(line, "Id")), attr(line, "AcceptedAnswerId")))
    questions.sort()
    chosen = {q[2]: q[3] for q in questions[:per_site]}          # question Id -> accepted answer Id

    # pass 2: copy the chosen questions and the answers worth keeping
    question_lines = {}
    answers = {}                                                 # question Id -> [(is_accepted, score, line)]
    for line in rows(source):
        kind = attr(line, "PostTypeId")
        if kind == "1":
            post_id = number(attr(line, "Id"))
            if post_id in chosen:
                question_lines[post_id] = line
        elif kind == "2":
            parent = number(attr(line, "ParentId"))
            if parent in chosen:
                accepted = attr(line, "Id") == chosen[parent]
                answers.setdefault(parent, []).append((accepted, number(attr(line, "Score")), line))

    os.makedirs(os.path.dirname(target), exist_ok=True)
    written = 0
    with gzip.open(target, "wt", encoding="utf-8", newline="\n") as out:
        out.write('<?xml version="1.0" encoding="utf-8"?>\n<posts>\n')
        for post_id in sorted(question_lines):
            out.write(question_lines[post_id] + "\n")
            best = sorted(answers.get(post_id, []), key=lambda a: (not a[0], -a[1]))[:ANSWERS_KEPT]
            for _, _, line in sorted(best, key=lambda a: attr(a[2], "Id")):
                out.write(line + "\n")
            written += 1
        out.write("</posts>\n")
    return written


def main():
    parser = argparse.ArgumentParser(description="Make a small multi-site sample from the Stack Exchange dumps.")
    parser.add_argument("--dumps", default=os.path.join("data", "dump"), help="folder with <site>/Posts.xml")
    parser.add_argument("--out", default=os.path.join("data", "sample", "dump"), help="where the sample goes")
    parser.add_argument("--per-site", type=int, default=250, help="threads per site (default 250)")
    args = parser.parse_args()

    total = 0
    size = 0
    for site in SITES:
        source = next((p for p in (os.path.join(args.dumps, site, "Posts.xml"),
                                   os.path.join(args.dumps, site, "Posts.xml.gz")) if os.path.exists(p)), None)
        if source is None:
            print(f"[{site}] skipped: no Posts.xml in {os.path.join(args.dumps, site)}")
            continue
        target = os.path.join(args.out, site, "Posts.xml.gz")
        count = make_site(source, target, args.per_site)
        total += count
        size += os.path.getsize(target)
        print(f"[{site}] {count} threads -> {target} ({os.path.getsize(target) / 1e6:.2f} MB)")
    print(f"done: {total} threads, {size / 1e6:.1f} MB in total")
    if size > 60e6:
        print("warning: that is big for GitHub; use a smaller --per-site")
    return 0 if total else 1


if __name__ == "__main__":
    sys.exit(main())
