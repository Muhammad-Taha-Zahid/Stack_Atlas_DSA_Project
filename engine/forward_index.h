// forward_index.h - for every DOCUMENT, the list of words it contains.
//
// Owner: Member 1 - Muhammad Muthar
//
//     forward index:   document  ->  words in it (with hits)
//     inverted index:  word      ->  documents containing it   (built FROM this)
//
// For each (document, word) pair we store a small "hit list", like in the
// Google paper:
//     counts     how many times the word occurs in the title, the tags,
//                the question body and the answers (4 numbers)
//     positions  where it occurs (word number 0, 1, 2, ... counted from the
//                start of the title), at most MAX_POSITIONS_PER_WORD of them
//
// Positions run across the fields in this order: title, tags, body, answers.
// So a small position also means "early in the document".
//
// File format (forward_index.bin) - a stream of 4-byte unsigned integers.
// For each document:
//
//     doc_id, record_length, number_of_words,
//         word_id, title_count, tags_count, body_count, answers_count,
//         number_of_positions, position, position, ...
//         word_id, ...                         (next word)
//
// record_length lets a reader load a whole document's record in one read.
#pragma once
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "../config.h"
#include "json.h"
#include "lexicon.h"
#include "tokenizer.h"

const int HEADER_SIZE = 3;   // doc_id, record_length, number_of_words

// The hit list of ONE word in ONE document.
struct WordHits {
    uint32_t counts[NUM_FIELDS] = {0, 0, 0, 0};   // title, tags, body, answers
    std::vector<uint32_t> positions;              // where it occurs (at most 32 kept)
};

// word ID -> its hits.  std::map keeps the word IDs sorted for us.
typedef std::map<int, WordHits> DocumentHits;

// Strings of a JSON list: ["a", "b"] -> {"a", "b"}
inline std::vector<std::string> json_strings(const Json& list) {
    std::vector<std::string> strings;
    for (const Json& item : list.items) strings.push_back(item.as_string());
    return strings;
}

// The four searchable parts of a document, in position order.
inline std::vector<std::vector<std::string>> document_fields(const Json& doc) {
    return {
        tokenize(doc.get("title").as_string()),
        tokenize_tags(json_strings(doc.get("tags"))),
        tokenize(doc.get("body").as_string()),
        tokenize(join(json_strings(doc.get("answers")), " ")),
    };
}

// Turn one document into its forward-index entry: the hits of every word.
// `length` is set to the total number of words in the document.
// New words are added to the lexicon on the way.
inline DocumentHits analyze_document(const Json& doc, Lexicon& lexicon, uint32_t& length) {
    DocumentHits hits;
    uint32_t position = 0;
    std::vector<std::vector<std::string>> fields = document_fields(doc);
    for (int field = 0; field < NUM_FIELDS; field++) {
        for (const std::string& word : fields[field]) {
            int word_id = lexicon.get_or_add(word);
            WordHits& entry = hits[word_id];        // creates an empty entry the first time
            entry.counts[field] += 1;
            if ((int)entry.positions.size() < MAX_POSITIONS_PER_WORD)
                entry.positions.push_back(position);
            position += 1;
        }
    }
    length = position;
    return hits;
}

// word ID -> total occurrences.  Used to update df and cf in the lexicon.
inline std::map<int, long long> word_counts(const DocumentHits& hits) {
    std::map<int, long long> counts;
    for (const auto& entry : hits) {
        const WordHits& h = entry.second;
        counts[entry.first] = (long long)h.counts[0] + h.counts[1] + h.counts[2] + h.counts[3];
    }
    return counts;
}

// Pack one document's hits into a list of unsigned ints (format above).
inline std::vector<uint32_t> encode_record(uint32_t doc_id, const DocumentHits& hits) {
    std::vector<uint32_t> record = {doc_id, 0, (uint32_t)hits.size()};
    for (const auto& entry : hits) {                 // already sorted by word ID
        const WordHits& h = entry.second;
        record.push_back((uint32_t)entry.first);
        for (int field = 0; field < NUM_FIELDS; field++) record.push_back(h.counts[field]);
        record.push_back((uint32_t)h.positions.size());
        for (uint32_t p : h.positions) record.push_back(p);
    }
    record[1] = (uint32_t)record.size();             // record_length
    return record;
}

// Read the next document's record from an open forward-index file.
// Returns false at the end of the file.
inline bool read_forward_record(std::ifstream& file, std::vector<uint32_t>& record) {
    uint32_t header[2];
    if (!file.read((char*)header, sizeof header)) return false;
    record.assign(header[1], 0);
    record[0] = header[0];
    record[1] = header[1];
    file.read((char*)(record.data() + 2), (header[1] - 2) * sizeof(uint32_t));
    return true;
}

// Read every document once, build the lexicon on the way, and write the
// forward index.  Returns the length (in words) of every document.
inline std::vector<uint32_t> build_forward_index(const std::string& documents_path,
                                                 const std::string& forward_path, Lexicon& lexicon) {
    std::vector<uint32_t> lengths;
    std::ifstream documents(documents_path, std::ios::binary);
    std::ofstream forward(forward_path, std::ios::binary);
    std::string line;
    while (std::getline(documents, line)) {
        Json doc = Json::parse(line);
        uint32_t length = 0;
        DocumentHits hits = analyze_document(doc, lexicon, length);
        lexicon.record_document(word_counts(hits));
        std::vector<uint32_t> record = encode_record((uint32_t)doc.get("doc_id").as_int(), hits);
        forward.write((const char*)record.data(), record.size() * sizeof(uint32_t));
        lengths.push_back(length);
        if (lengths.size() % 10000 == 0)
            std::cout << "  " << lengths.size() << " documents, " << lexicon.size() << " distinct words\n";
    }
    return lengths;
}

// Readable version of one record (used by tests and the inspect command).
struct ForwardEntry {
    uint32_t word_id;
    uint32_t counts[NUM_FIELDS];
    std::vector<uint32_t> positions;
};

inline std::vector<ForwardEntry> decode_record(const std::vector<uint32_t>& record) {
    std::vector<ForwardEntry> entries;
    size_t i = HEADER_SIZE;
    for (uint32_t w = 0; w < record[2]; w++) {
        ForwardEntry entry;
        entry.word_id = record[i];
        for (int field = 0; field < NUM_FIELDS; field++) entry.counts[field] = record[i + 1 + field];
        uint32_t n_positions = record[i + 5];
        entry.positions.assign(record.begin() + i + 6, record.begin() + i + 6 + n_positions);
        entries.push_back(entry);
        i += 6 + n_positions;
    }
    return entries;
}
