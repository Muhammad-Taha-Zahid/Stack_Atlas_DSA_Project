// barrel_loader.hpp - loads only the posting lists a query needs (Deliverable 3).
//
// Input : the query words (already tokenized, lowercase), lexicon.txt and the barrel files
// Output: one posting list per known query word, plus stats about what was read
// Why   : the lexicon gives barrelID, offset and length of every word, so a query opens
//         only the barrel files of its own words and reads only their blocks (seek + read),
//         never a whole barrel. The short tier (title and tag hits) is tried first. If the
//         documents that contain all the words are fewer than minDocs, the full tier of
//         the same words is read as well (Brin and Page, section 4.2.6).
// Words that are not in the lexicon are ignored, so they do not stop the other words
// from matching.
// Complexity: O(W log W + bytes read) for W query words; counting the common documents
//         is one merge over the lists, O(total postings).
#pragma once
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

#include "inverted_index.hpp"
#include "lexicon.hpp"
#include "tiers.hpp"

// what the last load() did on disk
struct LoadStats {
    int shortBarrelsOpened = 0;
    int fullBarrelsOpened = 0;
    std::uint64_t shortBytesRead = 0;
    std::uint64_t fullBytesRead = 0;

    int barrelsOpened() const { return shortBarrelsOpened + fullBarrelsOpened; }
    std::uint64_t bytesRead() const { return shortBytesRead + fullBytesRead; }
};

struct QueryLists {
    std::vector<std::string> words;       // query words found in the lexicon, no duplicates
    std::vector<PostingList> lists;       // lists[i] belongs to words[i]
    Tier tier = Tier::Short;              // tier the lists in this result came from
    std::size_t commonDocs = 0;           // documents that contain every word in words
};

class BarrelLoader {
public:
    BarrelLoader(const Lexicon& lexicon, const std::string& indexDir, std::size_t minDocs = 10);

    QueryLists load(const std::vector<std::string>& words);

    const LoadStats& stats() const { return stats_; }
    void printStats(std::ostream& out) const;

private:
    // reads the blocks of the given words from one tier, one open per barrel file
    std::vector<PostingList> readTier(const std::vector<std::uint32_t>& wordIDs, Tier tier);

    const Lexicon& lexicon_;
    std::string indexDir_;
    std::size_t minDocs_;
    LoadStats stats_;
};

// number of documents that appear in every list (lists are sorted by docID), 0 if there are none
std::size_t countCommonDocs(const std::vector<PostingList>& lists);
