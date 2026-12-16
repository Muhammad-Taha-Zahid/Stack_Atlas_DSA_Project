// parser.h - reads the Stack Exchange dump (Posts.xml) and writes our
// own simple document file (documents.jsonl).
//
// Owner: Member 1 - Muhammad Muthar
//
// Posts.xml has one <row .../> per post.  PostTypeId tells us what it is:
//     1 = question      2 = answer      (other types are tag wikis etc. - skipped)
//
// One DOCUMENT in our search engine = one question thread: the question plus its accepted answer
// and up to two more top-scored answers (ANSWERS_KEPT in config.h).  Every document knows which
// of the ten Stack Exchange sites (SITES in config.h) it comes from.
// Answers point to their question with ParentId, so we:
//     1. read the XML once, keeping questions and answers in two hash maps
//     2. attach every answer to its question
//     3. write one JSON line per question, in order of question Id
//
// The file is read in small pieces ("streaming"), so a 1 GB Posts.xml is
// never loaded into memory as a whole.  A .gz file (like our sample in
// data/sample/) is unzipped on the fly with the zlib library.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifndef STACKATLAS_NO_ZLIB
#include <zlib.h>
#endif

#include "docstore.h"
#include "json.h"
#include "tokenizer.h"

// ---------------------------------------------------------------------------
// Reading <row .../> elements from an XML file
// ---------------------------------------------------------------------------
// One <row>: attribute name -> value, e.g. {"Id": "1", "PostTypeId": "1", "Title": "..."}
typedef std::map<std::string, std::string> Row;

class XmlRowReader {
public:
    explicit XmlRowReader(const std::string& path) {
#ifndef STACKATLAS_NO_ZLIB
        gz = gzopen(path.c_str(), "rb");     // zlib also reads normal (not zipped) files
        ok = (gz != nullptr);
#else
        plain = std::fopen(path.c_str(), "rb");
        ok = (plain != nullptr) && !ends_with(path, ".gz");
#endif
    }
    ~XmlRowReader() {
#ifndef STACKATLAS_NO_ZLIB
        if (gz) gzclose(gz);
#else
        if (plain) std::fclose(plain);
#endif
    }

    bool opened() const { return ok; }

    // Read the next <row .../>.  Returns false at the end of the file.
    // If the file was cut short (e.g. a sample), we simply stop at that point.
    bool next_row(Row& row) {
        row.clear();
        while (true) {
            int c = next_char();
            if (c == EOF) return false;
            if (c != '<') continue;
            std::string tag = read_name();
            if (tag != "row") {             // <posts>, </posts>, <?xml ...?>: skip
                skip_until('>');
                continue;
            }
            return read_attributes(row);
        }
    }

private:
    bool ok = false;
#ifndef STACKATLAS_NO_ZLIB
    gzFile gz = nullptr;
#else
    FILE* plain = nullptr;
#endif
    char buffer[1 << 16];
    int buffer_size = 0, buffer_pos = 0;
    int peeked = -2;                  // a character we looked at but did not use yet

    int read_from_file() {
        if (buffer_pos == buffer_size) {
#ifndef STACKATLAS_NO_ZLIB
            buffer_size = gz ? gzread(gz, buffer, sizeof buffer) : 0;
#else
            buffer_size = plain ? (int)std::fread(buffer, 1, sizeof buffer, plain) : 0;
#endif
            buffer_pos = 0;
            if (buffer_size <= 0) { buffer_size = 0; return EOF; }
        }
        return (unsigned char)buffer[buffer_pos++];
    }

    int next_char() {
        if (peeked != -2) { int c = peeked; peeked = -2; return c; }
        return read_from_file();
    }

    int peek_char() {
        if (peeked == -2) peeked = read_from_file();
        return peeked;
    }

    std::string read_name() {
        std::string name;
        while (true) {
            int c = peek_char();
            if (c == EOF || c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '>' || c == '/' || c == '=') break;
            name += (char)next_char();
        }
        return name;
    }

    void skip_until(char wanted) {
        int c;
        do { c = next_char(); } while (c != EOF && c != wanted);
    }

    // name="value" name="value" ... />
    bool read_attributes(Row& row) {
        while (true) {
            int c = next_char();
            if (c == EOF) return false;                       // file ended in the middle of a row
            if (c == '/' || c == '>') {
                if (c == '/') skip_until('>');
                return true;
            }
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') continue;
            std::string name(1, (char)c);
            name += read_name();
            while (peek_char() == ' ') next_char();
            if (next_char() != '=') return false;
            while (peek_char() == ' ') next_char();
            int quote = next_char();                            // " or '
            if (quote != '"' && quote != '\'') return false;
            std::string value;
            while (true) {
                int v = next_char();
                if (v == EOF) return false;
                if (v == quote) break;
                // In XML, a real line break inside an attribute counts as a space.
                value += (v == '\n' || v == '\r' || v == '\t') ? ' ' : (char)v;
            }
            row[name] = decode_entities(value);   // &lt;p&gt; -> <p>
        }
    }
};

// ---------------------------------------------------------------------------
// Small conversions
// ---------------------------------------------------------------------------
// Tags come in two formats depending on the dump year:
//     "|java|design-patterns|"   (2024 and later)
//     "<java><design-patterns>"  (older dumps)
// Both become ["java", "design-patterns"].
inline std::vector<std::string> parse_tags(const std::string& raw) {
    std::vector<std::string> tags;
    std::string current;
    for (char c : raw) {
        if (c == '|' || c == '<' || c == '>') {
            if (!current.empty()) tags.push_back(current);
            current.clear();
        } else current += c;
    }
    if (!current.empty()) tags.push_back(current);
    return tags;
}

// Number of days from 1 Jan 1970 to year-month-day (a well-known formula).
inline long long days_since_1970(long long year, long long month, long long day) {
    year -= (month <= 2);
    long long era = (year >= 0 ? year : year - 399) / 400;
    long long year_of_era = year - era * 400;
    long long day_of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    long long day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return era * 146097 + day_of_era - 719468;
}

// "2010-09-01T19:34:48.000" -> seconds since 1 Jan 1970 (a Unix timestamp).  Bad text -> 0.
inline long long parse_date(const std::string& raw) {
    if (raw.size() < 19) return 0;
    const char* pattern = "dddd-dd-ddTdd:dd:dd";
    for (int i = 0; i < 19; i++) {
        bool digit = raw[i] >= '0' && raw[i] <= '9';
        if (pattern[i] == 'd' ? !digit : raw[i] != pattern[i]) return 0;
    }
    auto number = [&](int start, int length) { return std::stoll(raw.substr(start, length)); };
    long long year = number(0, 4), month = number(5, 2), day = number(8, 2);
    long long hour = number(11, 2), minute = number(14, 2), second = number(17, 2);
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 59) return 0;
    return days_since_1970(year, month, day) * 86400 + hour * 3600 + minute * 60 + second;
}

// "42" -> 42 ; anything that is not a whole number -> fallback
inline long long to_int(const std::string& raw, long long fallback = 0) {
    std::string text = strip(raw);
    if (text.empty()) return fallback;
    size_t start = (text[0] == '-' || text[0] == '+') ? 1 : 0;
    if (start == text.size()) return fallback;
    for (size_t i = start; i < text.size(); i++)
        if (text[i] < '0' || text[i] > '9') return fallback;
    try { return std::stoll(text); } catch (...) { return fallback; }
}

// The value of an attribute, or "" if the row does not have it.
inline std::string attribute(const Row& row, const std::string& name) {
    auto found = row.find(name);
    return found == row.end() ? "" : found->second;
}

inline Json string_list(const std::vector<std::string>& strings) {
    Json list = Json::array();
    for (const std::string& s : strings) list.push(Json(s));
    return list;
}

// Number of whitespace-separated words in the whole document.
inline size_t rough_word_count(const std::string& title, const std::vector<std::string>& tags,
                               const std::string& body, const std::vector<std::string>& answers) {
    size_t count = split_on_spaces(title).size() + split_on_spaces(join(tags, " ")).size() +
                   split_on_spaces(body).size();
    for (const std::string& answer : answers) count += split_on_spaces(answer).size();
    return count;
}

// ---------------------------------------------------------------------------
// Posts.xml -> documents.jsonl
// ---------------------------------------------------------------------------
struct Question {
    long long post_id;
    std::string title, body, accepted_answer_id, license, owner;
    std::vector<std::string> tags;
    long long score, views, created, answer_count;
};

struct Answer {
    std::string id;
    long long score;
    std::string text;
};

// One site to read: its key (see SITES in config.h) and the path of its Posts.xml (or .gz).
struct SiteSource {
    std::string key, path;
};

// What pass 1 remembers about every question (no text, so it stays small).
struct QuestionLight {
    long long post_id, score, views;
    bool answered;
};

// Which questions of one site go into the index.
//   * per_site_limit == 0, or the site has no more questions than the limit: ALL questions.
//   * otherwise: the best-scored questions that have an answer (ties: more views, then older).
inline std::unordered_set<long long> choose_questions(std::vector<QuestionLight>& all, int per_site_limit) {
    std::unordered_set<long long> chosen;
    if (per_site_limit <= 0 || all.size() <= (size_t)per_site_limit) {
        for (const QuestionLight& q : all) chosen.insert(q.post_id);
        return chosen;
    }
    std::vector<QuestionLight> answered;
    for (const QuestionLight& q : all)
        if (q.answered) answered.push_back(q);
    size_t keep = std::min(answered.size(), (size_t)per_site_limit);
    std::partial_sort(answered.begin(), answered.begin() + keep, answered.end(),
                      [](const QuestionLight& a, const QuestionLight& b) {
                          if (a.score != b.score) return a.score > b.score;
                          if (a.views != b.views) return a.views > b.views;
                          return a.post_id < b.post_id;
                      });
    for (size_t i = 0; i < keep; i++) chosen.insert(answered[i].post_id);
    return chosen;
}

// Convert the Posts.xml of every site into ONE documents.jsonl (+ offsets + metadata) in index_dir.
// Each site is read twice: pass 1 picks the questions to keep, pass 2 reads their text and answers.
// Memory stays small because only the chosen questions are kept as text.
// Returns a few statistics for the report.
inline Json parse_sites(const std::vector<SiteSource>& sources, const std::string& index_dir, int per_site_limit) {
    auto start = std::chrono::steady_clock::now();
    DocStoreWriter writer(index_dir);
    std::vector<size_t> word_counts;
    long long rows_read = 0;
    Json per_site = Json::array();

    for (const SiteSource& source : sources) {
        long long site_rows = 0, site_questions = 0;
        std::vector<QuestionLight> light;
        {   // ---- pass 1: a light record of every question ----
            XmlRowReader reader(source.path);
            if (!reader.opened()) throw std::runtime_error("cannot open " + source.path);
            std::cout << "[" << source.key << "] pass 1: choosing questions from " << source.path << " ...\n";
            Row row;
            while (reader.next_row(row)) {
                site_rows++;
                if (attribute(row, "PostTypeId") != "1") continue;
                QuestionLight q;
                q.post_id = to_int(attribute(row, "Id"));
                q.score = to_int(attribute(row, "Score"));
                q.views = to_int(attribute(row, "ViewCount"));
                q.answered = !attribute(row, "AcceptedAnswerId").empty() || to_int(attribute(row, "AnswerCount")) > 0;
                light.push_back(q);
            }
        }
        site_questions = (long long)light.size();
        std::unordered_set<long long> chosen = choose_questions(light, per_site_limit);
        light.clear();
        light.shrink_to_fit();

        std::unordered_map<std::string, Question> questions;           // question Id -> question
        std::unordered_map<std::string, std::vector<Answer>> answers;  // question Id -> its answers
        {   // ---- pass 2: the text of the chosen questions and of their answers ----
            XmlRowReader reader(source.path);
            std::cout << "[" << source.key << "] pass 2: reading " << chosen.size() << " of " << site_questions
                      << " questions ...\n";
            Row row;
            while (reader.next_row(row)) {
                std::string post_type = attribute(row, "PostTypeId");
                if (post_type == "1") {
                    if (!chosen.count(to_int(attribute(row, "Id")))) continue;
                    Question q;
                    q.post_id = to_int(attribute(row, "Id"));
                    q.title = strip(strip_html(attribute(row, "Title")));
                    q.tags = parse_tags(attribute(row, "Tags"));
                    q.body = strip(strip_html(attribute(row, "Body")));
                    q.score = to_int(attribute(row, "Score"));
                    q.views = to_int(attribute(row, "ViewCount"));
                    q.created = parse_date(attribute(row, "CreationDate"));
                    q.accepted_answer_id = attribute(row, "AcceptedAnswerId");
                    q.answer_count = to_int(attribute(row, "AnswerCount"));
                    q.license = row.count("ContentLicense") ? attribute(row, "ContentLicense") : "CC BY-SA";
                    q.owner = attribute(row, "OwnerUserId");
                    if (q.owner.empty()) q.owner = attribute(row, "OwnerDisplayName");
                    questions[attribute(row, "Id")] = q;
                } else if (post_type == "2") {
                    if (!chosen.count(to_int(attribute(row, "ParentId")))) continue;
                    Answer a;
                    a.id = attribute(row, "Id");
                    a.score = to_int(attribute(row, "Score"));
                    a.text = strip(strip_html(attribute(row, "Body")));
                    answers[attribute(row, "ParentId")].push_back(a);
                }
            }
        }
        rows_read += site_rows;

        // Sort by the original post Id so doc IDs follow the site's order (sites keep the order of SITES).
        std::vector<const Question*> ordered;
        for (auto& entry : questions) ordered.push_back(&entry.second);
        std::sort(ordered.begin(), ordered.end(),
                  [](const Question* a, const Question* b) { return a->post_id < b->post_id; });

        long long site_documents = 0;
        for (const Question* q : ordered) {
            if (q->title.empty() && q->body.empty()) continue;
            std::vector<Answer> list = answers[std::to_string(q->post_id)];
            // Accepted answer first, then the others by score (highest first).
            std::stable_sort(list.begin(), list.end(), [&](const Answer& a, const Answer& b) {
                bool a_accepted = (a.id == q->accepted_answer_id), b_accepted = (b.id == q->accepted_answer_id);
                if (a_accepted != b_accepted) return a_accepted;
                return a.score > b.score;
            });
            std::vector<std::string> answer_texts;
            for (const Answer& a : list)
                if (!a.text.empty()) answer_texts.push_back(a.text);
            long long seen_answers = (long long)answer_texts.size();
            if (answer_texts.size() > (size_t)ANSWERS_KEPT) answer_texts.resize(ANSWERS_KEPT);

            Json doc = Json::object();
            doc.set("post_id", q->post_id);
            doc.set("title", q->title);
            doc.set("tags", string_list(q->tags));
            doc.set("body", q->body);
            doc.set("score", q->score);
            doc.set("views", q->views);
            doc.set("created", q->created);
            doc.set("answer_count", std::max(q->answer_count, seen_answers));
            doc.set("license", q->license);
            doc.set("owner", q->owner);
            doc.set("answers", string_list(answer_texts));
            doc.set("accepted", !q->accepted_answer_id.empty());
            doc.set("source", "stackexchange");
            doc.set("site", source.key);
            writer.add(doc);
            word_counts.push_back(rough_word_count(q->title, q->tags, q->body, answer_texts));
            site_documents++;
        }
        Json row_info = Json::object();
        row_info.set("site", source.key);
        row_info.set("questions_seen", site_questions);
        row_info.set("documents", site_documents);
        per_site.push(row_info);
        std::cout << "[" << source.key << "] " << site_documents << " documents written (of " << site_questions
                  << " questions)\n";
    }
    writer.close();

    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    Json stats = Json::object();
    stats.set("rows_read", rows_read);
    stats.set("documents", (long long)word_counts.size());
    stats.set("per_site_limit", (long long)per_site_limit);
    stats.set("sites", per_site);
    double median = 0, mean = 0;
    if (!word_counts.empty()) {
        std::vector<size_t> sorted = word_counts;
        std::sort(sorted.begin(), sorted.end());
        size_t n = sorted.size();
        median = (n % 2) ? sorted[n / 2] : (sorted[n / 2 - 1] + sorted[n / 2]) / 2.0;
        for (size_t c : sorted) mean += c;
        mean /= n;
    }
    if (median == (long long)median) stats.set("median_words", (long long)median);
    else stats.set("median_words", median);
    stats.set("mean_words", std::round(mean * 10) / 10);
    stats.set("seconds", std::round(seconds * 10) / 10);
    std::cout << "  wrote " << word_counts.size() << " documents (median " << median << " words) in "
              << std::round(seconds * 10) / 10 << " s\n";
    return stats;
}
