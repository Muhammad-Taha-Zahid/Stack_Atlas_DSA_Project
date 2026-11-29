"""
test_prepare_data.py - pytest checks for prepare_data.py.

Owner : Uswa Fatima (575207)
Covers: HTML stripping and code separation, answer attachment / selection,
        TSV escaping, and a tiny end-to-end run on a 2-thread Posts.xml.
Run   : python -m pytest python/tests -q   (from the repository root)
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))   # find prepare_data.py

import prepare_data as pd  # noqa: E402


# ---------------------------------------------------------------- HTML stripping
def test_strip_html_decodes_entities_and_removes_tags():
    text, code = pd.html_to_text_and_code("<p>Is a &lt; b &amp;&amp; c?</p>")
    assert text == "Is a < b && c?"
    assert code == ""


def test_block_tags_do_not_glue_words():
    text, _ = pd.html_to_text_and_code("<p>first</p><p>second</p><ul><li>a</li><li>b</li></ul>")
    assert text.split() == ["first", "second", "a", "b"]


def test_pre_code_goes_to_code_column_but_inline_code_stays():
    body = "<p>Use <code>len</code> here:</p><pre><code>x = len(s)\nprint(x)</code></pre><p>done</p>"
    text, code = pd.html_to_text_and_code(body)
    assert text == "Use len here: done"
    assert code == "x = len(s)\nprint(x)"


def test_empty_body():
    assert pd.html_to_text_and_code("") == ("", "")


def test_parse_tags_both_formats():
    assert pd.parse_tags("|visas|germany|transit|") == "visas germany transit"
    assert pd.parse_tags("<visas><germany>") == "visas germany"


# ---------------------------------------------------------------- answer attachment
def _answer(aid, score):
    return {"Id": str(aid), "Score": str(score), "PostTypeId": "2", "Body": f"<p>a{aid}</p>"}


def test_accepted_answer_first_then_top_two_by_score():
    question = {"Id": "1", "AcceptedAnswerId": "13"}
    answers = [_answer(10, 5), _answer(11, 50), _answer(12, 7), _answer(13, 1), _answer(14, -2)]
    chosen = [a["Id"] for a in pd.choose_answers(question, answers)]
    assert chosen == ["13", "11", "12"]          # accepted, then scores 50 and 7


def test_no_accepted_answer_takes_top_two():
    chosen = [a["Id"] for a in pd.choose_answers({"Id": "1"}, [_answer(5, 1), _answer(6, 9), _answer(7, 3)])]
    assert chosen == ["6", "7"]


def test_answers_attach_to_parent_question(tmp_path):
    xml = tmp_path / "Posts.xml"
    xml.write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n<posts>\n'
        '  <row Id="1" PostTypeId="1" Title="Q one" Body="&lt;p&gt;q1&lt;/p&gt;" Score="3" />\n'
        '  <row Id="2" PostTypeId="1" Title="Q two" Body="&lt;p&gt;q2&lt;/p&gt;" Score="1" />\n'
        '  <row Id="3" PostTypeId="2" ParentId="2" Body="&lt;p&gt;for two&lt;/p&gt;" Score="4" />\n'
        '  <row Id="4" PostTypeId="2" ParentId="1" Body="&lt;p&gt;for one&lt;/p&gt;" Score="2" />\n'
        '  <row Id="5" PostTypeId="5" Body="&lt;p&gt;tag wiki, ignored&lt;/p&gt;" />\n'
        '</posts>\n', encoding="utf-8")
    questions, answers = pd.load_threads(xml, {"1", "2"})
    assert set(questions) == {"1", "2"}
    assert [a["Id"] for a in answers["1"]] == ["4"]
    assert [a["Id"] for a in answers["2"]] == ["3"]


# ---------------------------------------------------------------- escaping
def test_escape_removes_tabs_and_newlines():
    escaped = pd.escape_field("a\tb\nc\rd")
    assert "\t" not in escaped and "\n" not in escaped and "\r" not in escaped
    assert escaped == "a\\tb\\nc\\rd"


def test_escape_round_trip_including_backslashes():
    original = "path C:\\new\\table\tcol\nline \\n literal"
    assert pd.unescape_field(pd.escape_field(original)) == original


# ---------------------------------------------------------------- end to end
def test_build_document_has_12_columns_and_counts_words():
    question = {"Id": "1", "Title": "Sort a list", "Tags": "|python|sorting|",
                "Body": "<p>How do I sort?</p>", "Score": "5", "ViewCount": "10",
                "AnswerCount": "1", "AcceptedAnswerId": "2", "CreationDate": "2020-01-01T00:00:00"}
    answer = {"Id": "2", "Score": "3", "Body": "<p>Use sorted:</p><pre><code>sorted(xs)</code></pre>"}
    row, words = pd.build_document(0, "cs", question, [answer])
    assert len(row) == len(pd.COLUMNS) == 12
    assert row[5] == "1" and row[8] == "python sorting" and row[11] == "sorted(xs)"
    # sort a list | python sorting | how do i sort | use sorted | sorted xs
    assert words == 3 + 2 + 4 + 2 + 2


def test_sample_data_runs_and_median_is_at_least_100(tmp_path, monkeypatch, capsys):
    """Runs the real script on data/sample, the same command the README uses."""
    sample = Path(__file__).resolve().parents[2] / "data" / "sample"
    out = tmp_path / "docs.tsv"
    monkeypatch.setattr(sys, "argv", ["prepare_data.py", "--input-dir", str(sample), "--out", str(out)])
    pd.main()
    lines = out.read_text(encoding="utf-8").splitlines()
    assert lines[0].split("\t") == pd.COLUMNS
    assert all(len(line.split("\t")) == 12 for line in lines[1:])
    median = float(capsys.readouterr().out.split("Median words / doc :")[1].split()[0])
    assert median >= 100
