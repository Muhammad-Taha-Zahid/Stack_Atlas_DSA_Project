// delta_index.h - a small in-memory inverted index for documents added
// while the engine is running.
//
// Owner: Member 3 - Muhammad Asad
//
// Rewriting barrel files for every single new document would be slow and
// would get in the way of searches.  Instead (like real search engines):
//
//     1. a new document is analysed exactly like during the big build
//        (same tokenizer, same lexicon, same hit lists)
//     2. its hits go into this DELTA index in memory - this takes milliseconds,
//        and the document is searchable immediately
//     3. searches read   barrel list + delta list   for every word
//     4. when the delta holds DELTA_MERGE_THRESHOLD documents (or on request),
//        it is merged into the barrel files in the background (barrels.h)
//
// New documents get doc IDs larger than all existing ones, so a barrel list
// followed by a delta list is still sorted by doc ID.
#pragma once
#include <unordered_map>
#include <vector>

#include "forward_index.h"
#include "postings.h"

class DeltaIndex {
public:
    std::unordered_map<int, PostingList> lists;   // word ID -> PostingList (only new documents)
    std::vector<uint32_t> doc_ids;                // doc IDs held here, in order

    size_t size() const { return doc_ids.size(); }

    // hits: the result of analyze_document() for this document
    void add(uint32_t doc_id, const DocumentHits& hits) {
        for (const auto& entry : hits)
            lists[entry.first].add(doc_id, entry.second.counts, entry.second.positions);
        doc_ids.push_back(doc_id);
    }

    // The new documents' list for a word, or nullptr.
    const PostingList* get(int word_id) const {
        auto found = lists.find(word_id);
        return found == lists.end() ? nullptr : &found->second;
    }
};
