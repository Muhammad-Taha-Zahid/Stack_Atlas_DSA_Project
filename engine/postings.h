// postings.h - the posting list of ONE word, and how it is stored on disk.
//
// Owner: Member 2 - Muhammad Saad Murtaza
//
// A posting list says: "this word appears in these documents, this often,
// at these positions".  Documents are kept SORTED by doc ID, which is what
// makes fast intersection (intersect.h) and binary search possible.
//
// We store it as four parallel arrays ("columns") instead of a list of
// small objects, because packed arrays are tiny in memory and can be read
// from disk in a single call:
//
//     doc_ids      [ 3,   17,   42 ]              one entry per document
//     counts       [ 1,0,2,0,  0,1,5,3,  ... ]    4 numbers per document:
//                                                 title, tags, body, answers
//     pos_offsets  [ 0,   3,    12,   15 ]        positions of document i are
//     positions    [ 0,8,20, 2,4,9,...  ]         positions[pos_offsets[i] .. pos_offsets[i+1]-1]
//
// On disk (inside a barrel file) one posting list is:
//     n, total_positions, doc_ids..., counts..., pos_offsets..., positions...
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../config.h"

const uint32_t COUNT_LIMIT = 65535;    // counts are stored in 2 bytes

struct PostingList {
    std::vector<uint32_t> doc_ids;
    std::vector<uint16_t> counts;
    std::vector<uint32_t> pos_offsets = {0};
    std::vector<uint32_t> positions;

    size_t size() const { return doc_ids.size(); }

    // ---- building -------------------------------------------------------------
    // Append one document.  doc_id must be larger than every doc already here.
    void add(uint32_t doc_id, const uint32_t field_counts[NUM_FIELDS], const std::vector<uint32_t>& new_positions) {
        doc_ids.push_back(doc_id);
        for (int field = 0; field < NUM_FIELDS; field++)
            counts.push_back((uint16_t)std::min(field_counts[field], COUNT_LIMIT));
        positions.insert(positions.end(), new_positions.begin(), new_positions.end());
        pos_offsets.push_back((uint32_t)positions.size());
    }

    // ---- reading --------------------------------------------------------------
    // How often the word occurs in one field of the i-th document of the list.
    uint32_t field_count(size_t i, int field) const { return counts[4 * i + field]; }

    std::vector<uint32_t> positions_of(size_t i) const {
        return std::vector<uint32_t>(positions.begin() + pos_offsets[i], positions.begin() + pos_offsets[i + 1]);
    }

    // Index of doc_id in this list, or -1.  Binary search: O(log n),
    // because doc_ids is sorted.  `start` = where to begin looking.
    long find(uint32_t doc_id, size_t start = 0) const {
        auto it = std::lower_bound(doc_ids.begin() + std::min(start, doc_ids.size()), doc_ids.end(), doc_id);
        if (it != doc_ids.end() && *it == doc_id) return (long)(it - doc_ids.begin());
        return -1;
    }

    // New list = this list followed by `other`.  Used to put newly added
    // documents (which always have bigger doc IDs) after the barrel's list,
    // so the result is still sorted.
    PostingList concat(const PostingList& other) const {
        PostingList joined = *this;
        if (other.size() == 0) return joined;
        uint32_t shift = (uint32_t)positions.size();
        joined.doc_ids.insert(joined.doc_ids.end(), other.doc_ids.begin(), other.doc_ids.end());
        joined.counts.insert(joined.counts.end(), other.counts.begin(), other.counts.end());
        for (size_t k = 1; k < other.pos_offsets.size(); k++)
            joined.pos_offsets.push_back(other.pos_offsets[k] + shift);
        joined.positions.insert(joined.positions.end(), other.positions.begin(), other.positions.end());
        return joined;
    }

    // ---- disk format ------------------------------------------------------------
    std::string to_bytes() const {
        uint32_t header[2] = {(uint32_t)doc_ids.size(), (uint32_t)positions.size()};
        std::string bytes;
        bytes.append((const char*)header, sizeof header);
        bytes.append((const char*)doc_ids.data(), doc_ids.size() * 4);
        bytes.append((const char*)counts.data(), counts.size() * 2);
        bytes.append((const char*)pos_offsets.data(), pos_offsets.size() * 4);
        bytes.append((const char*)positions.data(), positions.size() * 4);
        return bytes;
    }

    // Inverse of to_bytes.  Each array is filled with ONE memcpy.
    static PostingList from_bytes(const char* data) {
        uint32_t n, n_positions;
        std::memcpy(&n, data, 4);
        std::memcpy(&n_positions, data + 4, 4);
        const char* p = data + 8;
        PostingList list;
        list.doc_ids.resize(n);
        list.counts.resize(4 * (size_t)n);
        list.pos_offsets.resize(n + 1);
        list.positions.resize(n_positions);
        std::memcpy(list.doc_ids.data(), p, n * 4);                 p += n * 4;
        std::memcpy(list.counts.data(), p, 4 * (size_t)n * 2);      p += 4 * (size_t)n * 2;
        std::memcpy(list.pos_offsets.data(), p, (n + 1) * 4);       p += (n + 1) * 4;
        std::memcpy(list.positions.data(), p, (size_t)n_positions * 4);
        return list;
    }
};

// Posting lists are shared between the cache and the searches, without copying.
// (A shared_ptr frees the list automatically when nobody uses it any more.)
typedef std::shared_ptr<const PostingList> PostingListPtr;
