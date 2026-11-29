"""
prepare_data.py - turn Stack Exchange Posts.xml files into one plain docs.tsv.

Owner : Uswa Fatima (575207)
Input : --input-dir with one folder per site, each holding Posts.xml
        (the same layout as the extracted Stack Exchange data dump), e.g.
            data/sample/cs.stackexchange.com/Posts.xml
Output: docs.tsv, one question thread per line, 12 tab-separated columns:
        docID site score viewCount answerCount hasAccepted creationDate
        title tags questionText answerText codeText
        Then prints the number of docs and the median / mean word count.

How   : two streaming passes over each Posts.xml with lxml.iterparse.
        Pass 1 keeps only question Ids, picks a random sample of N.
        Pass 2 keeps full rows only for sampled questions and their answers.
Complexity: time O(P) per site (P = rows in Posts.xml, each row read twice);
        memory O(N threads), independent of the size of Posts.xml, because
        every parsed row is cleared right after it is used.
"""
import argparse
import random
import re
import statistics
from pathlib import Path

from lxml import etree, html

QUESTION, ANSWER = "1", "2"           # PostTypeId values in the dump
MAX_EXTRA_ANSWERS = 2                 # top-scored answers besides the accepted one
TOKEN_RE = re.compile(r"[a-z0-9]+")   # same token rule as the C++ tokenizer
# Block tags get a space after them, otherwise "</p><p>" glues two words together.
BLOCK_TAGS = {"p", "br", "li", "ul", "ol", "div", "blockquote", "tr", "td",
              "th", "h1", "h2", "h3", "h4", "h5", "h6", "hr"}
COLUMNS = ["docID", "site", "score", "viewCount", "answerCount", "hasAccepted",
           "creationDate", "title", "tags", "questionText", "answerText", "codeText"]


# ---------------------------------------------------------------- text helpers
def html_to_text_and_code(body):
    """Split one post's HTML into (plain text, code text). Entities are decoded."""
    if not body or not body.strip():
        return "", ""
    root = html.fragment_fromstring(body, create_parent="div")
    code_parts = []
    for pre in root.findall(".//pre"):                 # <pre><code> = code block
        code_parts.append(pre.text_content().strip())
        pre.drop_tree()                                # keeps the tail text
    for el in root.iter():
        if el.tag in BLOCK_TAGS:
            el.tail = " " + (el.tail or "")
    text = " ".join(root.text_content().split())       # collapse all whitespace
    return text, "\n".join(code_parts)


def parse_tags(raw):
    """'|visas|germany|' (new dumps) or '<visas><germany>' (old dumps) -> 'visas germany'."""
    return " ".join(t for t in re.split(r"[|<>]", raw or "") if t)


def escape_field(s):
    """Make a value safe for one TSV cell. Backslash first so it is not doubled twice."""
    return (s.replace("\\", "\\\\").replace("\t", "\\t")
             .replace("\n", "\\n").replace("\r", "\\r"))


def unescape_field(s):
    """Inverse of escape_field (the C++ reader does the same thing)."""
    out, i = [], 0
    codes = {"t": "\t", "n": "\n", "r": "\r", "\\": "\\"}
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s) and s[i + 1] in codes:
            out.append(codes[s[i + 1]])
            i += 2
        else:
            out.append(s[i])
            i += 1
    return "".join(out)


def count_words(*texts):
    return sum(len(TOKEN_RE.findall(t.lower())) for t in texts)


# ---------------------------------------------------------------- XML streaming
def iter_rows(xml_path):
    """Yield each <row> as a dict, then free it, so memory stays constant."""
    for _, elem in etree.iterparse(str(xml_path), events=("end",), tag="row"):
        yield dict(elem.attrib)
        elem.clear()
        while elem.getprevious() is not None:          # drop already-seen siblings
            del elem.getparent()[0]


def sample_question_ids(xml_path, per_site, rng):
    """Pass 1: collect only question Ids, then sample up to per_site of them."""
    ids = [r["Id"] for r in iter_rows(xml_path) if r.get("PostTypeId") == QUESTION]
    if len(ids) > per_site:
        ids = rng.sample(ids, per_site)
    return set(ids)


def load_threads(xml_path, wanted):
    """Pass 2: keep sampled questions and every answer whose ParentId is sampled."""
    questions, answers = {}, {qid: [] for qid in wanted}
    for r in iter_rows(xml_path):
        kind = r.get("PostTypeId")
        if kind == QUESTION and r["Id"] in wanted:
            questions[r["Id"]] = r
        elif kind == ANSWER and r.get("ParentId") in wanted:
            answers[r["ParentId"]].append(r)
    return questions, answers


def choose_answers(question, answers):
    """Accepted answer first, then the top-scored others (ties: lower Id first)."""
    accepted_id = question.get("AcceptedAnswerId")
    accepted = [a for a in answers if a["Id"] == accepted_id]
    others = sorted((a for a in answers if a["Id"] != accepted_id),
                    key=lambda a: (-int(a.get("Score", 0)), int(a["Id"])))
    return accepted + others[:MAX_EXTRA_ANSWERS]


# ---------------------------------------------------------------- documents
def build_document(doc_id, site, question, answers):
    """Return (list of 12 column values, word count) for one thread."""
    q_text, q_code = html_to_text_and_code(question.get("Body", ""))
    answer_texts, code_parts = [], [q_code] if q_code else []
    for a in choose_answers(question, answers):
        a_text, a_code = html_to_text_and_code(a.get("Body", ""))
        answer_texts.append(a_text)
        if a_code:
            code_parts.append(a_code)
    title = " ".join(question.get("Title", "").split())
    tags = parse_tags(question.get("Tags"))
    answer_text, code_text = " ".join(answer_texts), "\n".join(code_parts)
    row = [str(doc_id), site, question.get("Score", "0"),
           question.get("ViewCount", "0"), question.get("AnswerCount", str(len(answers))),
           "1" if question.get("AcceptedAnswerId") else "0",
           question.get("CreationDate", ""), title, tags, q_text, answer_text, code_text]
    return row, count_words(title, tags, q_text, answer_text, code_text)


def site_dirs(input_dir):
    """Every sub-folder that contains a Posts.xml is one site; sorted for stable docIDs."""
    return sorted(p for p in Path(input_dir).iterdir() if (p / "Posts.xml").is_file())


def main():
    ap = argparse.ArgumentParser(description="Posts.xml -> docs.tsv")
    ap.add_argument("--input-dir", required=True, help="folder of <site>/Posts.xml")
    ap.add_argument("--out", required=True, help="output docs.tsv")
    ap.add_argument("--per-site", type=int, default=10000, help="threads per site")
    ap.add_argument("--seed", type=int, default=42, help="random seed for sampling")
    args = ap.parse_args()

    rng, word_counts, doc_id = random.Random(args.seed), [], 0
    with open(args.out, "w", encoding="utf-8", newline="\n") as out:
        out.write("\t".join(COLUMNS) + "\n")
        for site_dir in site_dirs(args.input_dir):
            xml_path = site_dir / "Posts.xml"
            wanted = sample_question_ids(xml_path, args.per_site, rng)
            questions, answers = load_threads(xml_path, wanted)
            for qid in sorted(questions, key=int):     # sorted -> reproducible docIDs
                row, words = build_document(doc_id, site_dir.name,
                                            questions[qid], answers[qid])
                out.write("\t".join(escape_field(v) for v in row) + "\n")
                word_counts.append(words)
                doc_id += 1
            print(f"{site_dir.name}: {len(questions)} threads")

    if not word_counts:
        print("No documents found.")
        return
    print(f"Documents          : {len(word_counts)}")
    print(f"Median words / doc : {statistics.median(word_counts):.1f}")
    print(f"Mean words / doc   : {statistics.mean(word_counts):.1f}")


if __name__ == "__main__":
    main()
