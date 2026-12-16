// docstore.h - stores the documents themselves and their ranking metadata.
//
// Owner: Member 1 - Muhammad Muthar
//
// The index tells us WHICH documents match; the doc store gives us WHAT to
// show (title, snippet, link) and the numbers used for ranking.
//
// Files (inside index/):
//     documents.jsonl   one document per line, as JSON
//     doc_offsets.bin   byte position where each line starts
//                       -> to read document 5000 we jump straight to its line
//                          with seekg(offset) instead of reading 4999 lines
//     meta/*.bin        one array per ranking field, indexed by doc ID
//                       (score, views, created, accepted, answer_count, site, length)
//
// Doc IDs are simply 0, 1, 2, ... in the order documents were added.
#pragma once
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

#include "../config.h"
#include "binary_io.h"
#include "json.h"

inline std::string meta_path(const std::string& index_dir, const std::string& name) {
    return join_path(join_path(index_dir, META_DIR), name + ".bin");
}

// The ranking numbers of every document.  Entry [doc_id] belongs to that document.
struct Metadata {
    std::vector<int32_t> score;          // votes (can be negative)
    std::vector<uint32_t> views;
    std::vector<int64_t> created;        // Unix timestamp (seconds since 1 Jan 1970)
    std::vector<uint8_t> accepted;       // 1 if the question has an accepted answer
    std::vector<uint32_t> answer_count;
    std::vector<uint8_t> site;           // which Stack Exchange site (index in SITES, or SITE_USER)
    std::vector<uint32_t> length;        // number of words (filled in by the forward index)

    // Add the numbers of one more document (not its length).
    void add(const Json& doc) {
        score.push_back((int32_t)doc.get("score").as_int());
        views.push_back((uint32_t)doc.get("views").as_int());
        created.push_back(doc.get("created").as_int());
        accepted.push_back(doc.get("accepted").truthy() ? 1 : 0);
        answer_count.push_back((uint32_t)doc.get("answer_count").as_int());
        site.push_back((uint8_t)site_index(doc.get("site").as_string()));
    }

    void save(const std::string& index_dir, bool with_length) const {
        save_array(meta_path(index_dir, "score"), score);
        save_array(meta_path(index_dir, "views"), views);
        save_array(meta_path(index_dir, "created"), created);
        save_array(meta_path(index_dir, "accepted"), accepted);
        save_array(meta_path(index_dir, "answer_count"), answer_count);
        save_array(meta_path(index_dir, "site"), site);
        if (with_length) save_array(meta_path(index_dir, "length"), length);
    }

    void load(const std::string& index_dir) {
        score = load_array<int32_t>(meta_path(index_dir, "score"));
        views = load_array<uint32_t>(meta_path(index_dir, "views"));
        created = load_array<int64_t>(meta_path(index_dir, "created"));
        accepted = load_array<uint8_t>(meta_path(index_dir, "accepted"));
        answer_count = load_array<uint32_t>(meta_path(index_dir, "answer_count"));
        site = load_array<uint8_t>(meta_path(index_dir, "site"));
        length = load_array<uint32_t>(meta_path(index_dir, "length"));
    }
};

// Used once by the parser to write all documents in one go.
class DocStoreWriter {
public:
    explicit DocStoreWriter(const std::string& index_dir) : index_dir(index_dir) {
        fs::create_directories(join_path(index_dir, META_DIR));
        file.open(join_path(index_dir, DOCUMENTS_FILE), std::ios::binary);
    }

    int add(Json& doc) {
        int doc_id = (int)offsets.size();
        doc.set("doc_id", doc_id);
        std::string line = doc.dump() + "\n";
        offsets.push_back(position);
        file << line;
        position += (int64_t)line.size();
        meta.add(doc);
        return doc_id;
    }

    void close() {
        file.close();
        save_array(join_path(index_dir, DOC_OFFSETS_FILE), offsets);
        meta.save(index_dir, false);          // length is written by the forward index
    }

private:
    std::string index_dir;
    std::ofstream file;
    int64_t position = 0;
    std::vector<int64_t> offsets;
    Metadata meta;
};

// Read access to documents + metadata, and appending new documents.
class DocStore {
public:
    std::vector<int64_t> offsets;
    Metadata meta;
    int64_t oldest = 0, newest = 1;      // date range, used by the recency score

    explicit DocStore(const std::string& index_dir) : index_dir(index_dir) {
        documents_path = join_path(index_dir, DOCUMENTS_FILE);
        offsets_path = join_path(index_dir, DOC_OFFSETS_FILE);
        offsets = load_array<int64_t>(offsets_path);
        meta.load(index_dir);
        // Keep every array the same length (protects against a half-finished append).
        size_t n = offsets.size();
        if (meta.score.size() > n) meta.score.resize(n);
        if (meta.views.size() > n) meta.views.resize(n);
        if (meta.created.size() > n) meta.created.resize(n);
        if (meta.accepted.size() > n) meta.accepted.resize(n);
        if (meta.answer_count.size() > n) meta.answer_count.resize(n);
        meta.site.resize(n, (uint8_t)SITE_USER);      // an older index without sites: all "user"
        if (meta.length.size() > n) meta.length.resize(n);
        update_date_range();
    }

    size_t size() const { return offsets.size(); }

    // The full document (jump to its line with seekg, read one line).
    Json get(int doc_id) const {
        std::ifstream file(documents_path, std::ios::binary);
        file.seekg(offsets[doc_id]);
        std::string line;
        std::getline(file, line);
        return Json::parse(line);
    }

    double average_length() const {
        if (meta.length.empty()) return 1.0;
        double total = 0;
        for (uint32_t length : meta.length) total += length;
        return total / meta.length.size();
    }

    // Add a new document at the end of every file and return its doc ID.
    int append(Json& doc, uint32_t length) {
        int doc_id = (int)offsets.size();
        doc.set("doc_id", doc_id);
        std::string line = doc.dump() + "\n";
        std::ofstream file(documents_path, std::ios::binary | std::ios::app);
        file.seekp(0, std::ios::end);
        int64_t position = (int64_t)file.tellp();
        file << line;
        file.close();

        offsets.push_back(position);
        append_to_array_file(offsets_path, position);
        meta.add(doc);
        meta.length.push_back(length);
        append_to_array_file(meta_path(index_dir, "score"), meta.score.back());
        append_to_array_file(meta_path(index_dir, "views"), meta.views.back());
        append_to_array_file(meta_path(index_dir, "created"), meta.created.back());
        append_to_array_file(meta_path(index_dir, "accepted"), meta.accepted.back());
        append_to_array_file(meta_path(index_dir, "answer_count"), meta.answer_count.back());
        append_to_array_file(meta_path(index_dir, "site"), meta.site.back());
        append_to_array_file(meta_path(index_dir, "length"), meta.length.back());
        if (meta.created.back() > newest) newest = meta.created.back();
        return doc_id;
    }

private:
    std::string index_dir, documents_path, offsets_path;

    void update_date_range() {
        bool found = false;
        for (int64_t c : meta.created) {
            if (c <= 0) continue;
            if (!found) { oldest = newest = c; found = true; }
            oldest = std::min(oldest, c);
            newest = std::max(newest, c);
        }
        if (!found) { oldest = 0; newest = 1; }
    }
};
