// tiers.cpp - see tiers.hpp. Owner: Uswa Fatima (575207)
#include "tiers.hpp"

#include <cstdio>

bool isShortHit(Hit hit) {
    Field f = hitField(hit);
    return f == Field::Title || f == Field::Tag;
}

PostingList shortPostings(const PostingList& full) {
    PostingList result;
    for (const Posting& posting : full) {
        Posting kept;
        kept.docID = posting.docID;
        for (Hit hit : posting.hits)
            if (isShortHit(hit)) kept.hits.push_back(hit);
        // same order as the full list, so the short list is still sorted by docID
        if (!kept.hits.empty()) result.push_back(std::move(kept));
    }
    return result;
}

InvertedMap shortTier(const InvertedMap& full) {
    InvertedMap result;
    for (const auto& word : full) {
        PostingList list = shortPostings(word.second);
        // a word never seen in a title or tag has no short posting list at all
        if (!list.empty()) result.emplace(word.first, std::move(list));
    }
    return result;
}

std::string barrelFile(const std::string& dir, Tier tier, int barrel, const std::string& ext) {
    char number[8];
    std::snprintf(number, sizeof(number), "%02d", barrel);   // 5 -> "05", like forward_05.bin
    return dir + "/" + (tier == Tier::Short ? "short_" : "full_") + number + "." + ext;
}

void storeOffsets(Lexicon& lexicon, const std::vector<IndexEntry>& entries, Tier tier) {
    for (const IndexEntry& e : entries) {
        WordInfo& info = lexicon.info(e.wordID);
        if (tier == Tier::Full) {
            info.offset = e.offset;
            info.length = e.length;
        } else {
            info.shortOffset = e.offset;
            info.shortLength = e.length;
        }
    }
}
