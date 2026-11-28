#include "inverted_index.hpp"

#include <algorithm>


// I made this to put one document into the posting list of a word
void addPosting(InvertedMap& index, uint32_t wordID, uint32_t docID,
                const std::vector<uint16_t>& hits) {
    Posting newPosting;
    newPosting.docID = docID;
    newPosting.hits = hits;

    index[wordID].push_back(newPosting);
}


void sortPostings(InvertedMap& index) {
    for (auto& wordEntry : index) {
        PostingList& postingList = wordEntry.second;

        std::sort(postingList.begin(), postingList.end(),
                  [](const Posting& left, const Posting& right) {
                      return left.docID < right.docID;
                  });
    }
}