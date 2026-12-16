// new_documents.h - checking documents sent by users, and adding them.
//
// Owner: Member 3 - Muhammad Asad  (this was the second half of engine.py)
//
// A user can add documents three ways (the project asks for all of them):
//     manually     the "Add documents" page sends one JSON object
//     JSON file    one object, a list of objects, or {"documents": [...]}
//     text file    first line = title, the rest = body
// and also as an XML file in the dataset's own Posts.xml format.
#pragma once
#include <ctime>
#include <string>
#include <vector>

#include "engine.h"
#include "parser.h"
#include "tokenizer.h"

const size_t MAX_TITLE_CHARS = 300;
const size_t MAX_BODY_CHARS = 200000;

// Any JSON value as text, like Python's str(): "abc" -> abc, 12 -> 12.
inline std::string as_text(const Json& value) {
    if (value.is_string()) return value.text;
    if (value.is_null()) return "None";
    if (value.type == Json::BOOL) return value.boolean ? "True" : "False";
    return value.dump();
}

// The value of the first key present: our names first, then Stack Exchange's.
inline Json first_of(const Json& raw, const std::vector<std::string>& keys, const Json& fallback) {
    for (const std::string& key : keys) {
        const Json* value = raw.find(key);
        if (value && !value->is_null() && !(value->is_string() && value->text.empty())) return *value;
    }
    return fallback;
}

// A whole number from a number or from text such as "250"; anything else is an error.
inline long long whole_number(const Json& value) {
    if (value.is_number()) return value.as_int();
    if (value.type == Json::BOOL) return value.boolean ? 1 : 0;
    if (value.is_string()) {
        std::string text = strip(value.text);
        size_t start = (!text.empty() && (text[0] == '-' || text[0] == '+')) ? 1 : 0;
        bool digits = text.size() > start && text.find_first_not_of("0123456789", start) == std::string::npos;
        if (digits) return std::stoll(text);
    }
    throw DocumentError("score, views and created must be numbers");
}

// Turn user input into a document in our format, or throw DocumentError.
//
// Two spellings are accepted for every field, so a document can be written
// in our simple format OR in the dataset's own format (Posts.xml names):
//     title    / Title           body  / Body (HTML is removed)
//     tags     / Tags            ["a", "b"], "a, b", "|a|b|" or "<a><b>"
//     answers                    list of strings, or of {"Body": ...}
//     score    / Score           views / ViewCount
//     created  / CreationDate    Unix time or "2024-05-01T10:00:00"
//     accepted / AcceptedAnswerId
// When votes, views or a date are given, ranking uses them like for any
// other post; otherwise a new document starts with 0 votes, 0 views, today.
inline Json clean_document(const Json& raw) {
    if (!raw.is_object()) throw DocumentError("Each document must be a JSON object");
    std::string title = utf8_prefix(strip_html(as_text(first_of(raw, {"title", "Title"}, Json("")))), MAX_TITLE_CHARS);
    std::string body = strip_html(as_text(first_of(raw, {"body", "Body", "text"}, Json(""))));
    if (utf8_length(body) > MAX_BODY_CHARS)
        throw DocumentError("The body is too long (max 200,000 characters)");

    // tags: a list, or one text such as "a, b" / "|a|b|" / "<a><b>"
    std::vector<std::string> tags;
    Json raw_tags = first_of(raw, {"tags", "Tags"}, Json::array());
    if (raw_tags.is_string()) {
        std::string current;
        for (char c : raw_tags.text + " ") {
            if (c == '|' || c == '<' || c == '>' || c == ',' || space_length(std::string(1, c), 0)) {
                if (!current.empty()) tags.push_back(current);
                current.clear();
            } else current += c;
        }
    } else if (raw_tags.is_array()) {
        for (const Json& tag : raw_tags.items) tags.push_back(as_text(tag));
    }
    Json clean_tags = Json::array();
    for (size_t i = 0; i < tags.size() && i < 10; i++) clean_tags.push(Json(utf8_prefix(to_lower(strip(tags[i])), 35)));

    // answers: a list of texts, or of {"Body": ...} objects
    Json raw_answers = first_of(raw, {"answers", "Answers"}, Json::array());
    std::vector<Json> answer_list = raw_answers.is_array() ? raw_answers.items : std::vector<Json>{raw_answers};
    Json answers = Json::array();
    for (size_t i = 0; i < answer_list.size() && i < 50; i++) {
        const Json& a = answer_list[i];
        std::string text;
        if (a.is_object()) {
            Json b = a.get("Body");
            if (!b.truthy()) b = a.get("body");
            text = b.truthy() ? as_text(b) : "";
        } else text = as_text(a);
        text = strip_html(text);
        if (!text.empty()) answers.push(Json(text));
    }

    if (tokenize(title).empty() && tokenize(body).empty())
        throw DocumentError("A document needs a title or a body with at least one word");

    Json raw_created = first_of(raw, {"created", "CreationDate"}, Json());
    long long created = 0;
    if (raw_created.is_string()) created = parse_date(raw_created.text);
    else if (raw_created.truthy()) created = whole_number(raw_created);
    if (created == 0) created = (long long)std::time(nullptr);
    long long score = whole_number(first_of(raw, {"score", "Score"}, Json(0)));
    long long views = std::max(0LL, whole_number(first_of(raw, {"views", "ViewCount"}, Json(0))));
    bool accepted = first_of(raw, {"accepted", "AcceptedAnswerId"}, Json(false)).truthy() && answers.size() > 0;

    Json doc = Json::object();
    doc.set("post_id", Json());
    doc.set("title", title.empty() ? utf8_prefix(body, 80) : title);
    doc.set("tags", clean_tags);
    doc.set("body", body);
    doc.set("answers", answers);
    doc.set("score", score);
    doc.set("views", views);
    doc.set("created", created);
    doc.set("accepted", accepted);
    doc.set("answer_count", (long long)answers.size());
    doc.set("license", as_text(first_of(raw, {"license", "ContentLicense"}, Json("Added by a user of this search engine"))));
    doc.set("owner", as_text(first_of(raw, {"author", "OwnerDisplayName", "OwnerUserId"}, Json(""))));
    doc.set("source", "user");
    return doc;
}

inline Json SearchEngine::add_document(const Json& raw) {
    auto start = std::chrono::steady_clock::now();
    Json doc = clean_document(raw);
    int doc_id;
    uint32_t length;
    long long new_words;
    bool should_merge;
    {
        std::lock_guard<std::recursive_mutex> guard(lock);
        size_t vocabulary_before = lexicon.size();
        DocumentHits hits = analyze_document(doc, lexicon, length);   // same as in the big build
        std::map<int, long long> counts = word_counts(hits);
        lexicon.record_document(counts);
        doc_id = docstore->append(doc, length);
        delta->add((uint32_t)doc_id, hits);                            // searchable from now on
        quality.push_back(metadata_score(doc_id));
        avg_length += (length - avg_length) / docstore->size();      // running average
        autocomplete->add_title(doc.get("title").as_string());
        for (const auto& entry : counts) autocomplete->add_word(lexicon.words[entry.first], lexicon.df[entry.first]);
        new_words = (long long)(lexicon.size() - vocabulary_before);
        should_merge = (int)delta->size() >= merge_threshold;
    }
    if (should_merge) start_merge();
    Json result = Json::object();
    result.set("doc_id", doc_id);
    result.set("title", doc.get("title"));
    result.set("words", (long long)length);
    result.set("new_words", new_words);
    result.set("pending_merge", (long long)delta->size());
    result.set("took_ms", round_to(seconds_since(start) * 1000, 2));
    return result;
}

// Documents from an uploaded file in the dataset's own format: <row .../>
// lines like Posts.xml.  Questions (PostTypeId 1, or rows without a type)
// become documents; answers (PostTypeId 2) are attached by ParentId.
inline std::vector<Json> documents_from_xml(const std::string& path) {
    std::vector<Row> questions;
    std::map<std::string, std::vector<std::string>> answers;   // question Id -> answer bodies
    XmlRowReader reader(path);
    Row row;
    while (reader.next_row(row)) {
        std::string type = row.count("PostTypeId") ? row["PostTypeId"] : "1";
        if (type == "2") answers[attribute(row, "ParentId")].push_back(attribute(row, "Body"));
        else if (type == "1") questions.push_back(row);
    }
    if (questions.empty()) throw DocumentError("No <row> with a question found in the XML file");
    std::vector<Json> documents;
    for (const Row& question : questions) {
        Json doc = Json::object();
        for (const auto& attr : question) doc.set(attr.first, attr.second);
        Json list = Json::array();
        for (const std::string& body : answers[attribute(question, "Id")]) list.push(Json(body));
        doc.set("answers", list);
        documents.push_back(doc);
    }
    return documents;
}

// Is this text valid UTF-8?  (Every character is 1 to 4 bytes in a fixed pattern.)
inline bool valid_utf8(const std::string& text) {
    size_t i = 0;
    while (i < text.size()) {
        unsigned char c = text[i];
        int extra = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (extra < 0 || i + extra >= text.size()) return false;   // bad first byte, or cut short
        for (int k = 1; k <= extra; k++)
            if (((unsigned char)text[i + k] & 0xC0) != 0x80) return false;
        i += extra + 1;
    }
    return true;
}

// Documents from an uploaded file (saved on disk at `path`).
//     .json  one object, a list of objects, or {"documents": [...]}
//            (our field names or the dataset's, see clean_document)
//     .xml   rows in the dataset's own Posts.xml format
//     .txt   first line = title, the rest = body
inline std::vector<Json> parse_upload(const std::string& filename, const std::string& path) {
    std::string name = to_lower(filename);
    if (ends_with(name, ".xml")) return documents_from_xml(path);
    std::string text = read_whole_file(path);
    if (starts_with(text, "\xEF\xBB\xBF")) text = text.substr(3);       // remove a "byte order mark"
    if (!valid_utf8(text)) throw DocumentError("The file must be UTF-8 text");
    if (ends_with(name, ".json")) {
        Json data;
        try { data = Json::parse(text); } catch (const std::exception& error) {
            throw DocumentError(std::string("Invalid JSON: ") + error.what());
        }
        if (data.is_object() && data.get("documents").is_array()) data = data.get("documents");
        if (data.is_array()) return data.items;
        return {data};
    }
    if (ends_with(name, ".txt")) {
        std::vector<std::string> lines;
        std::string current, stripped = strip(text);
        for (size_t i = 0; i < stripped.size(); i++) {
            char c = stripped[i];
            if (c == '\r' && i + 1 < stripped.size() && stripped[i + 1] == '\n') continue;   // \r\n = one line break
            if (c == '\n' || c == '\r') { lines.push_back(current); current.clear(); }
            else current += c;
        }
        lines.push_back(current);
        if (stripped.empty()) throw DocumentError("The file is empty");
        Json doc = Json::object();
        doc.set("title", strip(lines[0]));
        doc.set("body", join(std::vector<std::string>(lines.begin() + 1, lines.end()), "\n"));
        return {doc};
    }
    throw DocumentError("Only .json, .xml and .txt files are accepted");
}
