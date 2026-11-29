#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// I wrote this header to fix the file format before writing any logic.
// hits are plain uint16_t here, the bit meaning comes from the forward index.

struct Posting {
    uint32_t docID;
    std::vector<uint16_t> hits;
};

using PostingList = std::vector<Posting>;

// map keeps wordIDs sorted, so the file gets written in wordID order
using InvertedMap = std::map<uint32_t, PostingList>;

struct IndexEntry {
    uint32_t wordID;
    uint64_t offset;
    uint32_t length;
};

void addPosting(InvertedMap& index, uint32_t wordID, uint32_t docID,
                const std::vector<uint16_t>& hits);

void sortPostings(InvertedMap& index);

bool writeInverted(const InvertedMap& index,
                   const std::string& binPath,
                   const std::string& idxPath);

bool readIdx(const std::string& idxPath, std::vector<IndexEntry>& entries);

PostingList lookupWord(const std::string& binPath, const IndexEntry& entry);