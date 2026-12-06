#include "build_inverted.hpp"

#include <filesystem>
#include <stdexcept>
#include <vector>

#include "inverted_index.hpp"
#include "tiers.hpp"


// writes one tier of one barrel and copies the offsets of its words into the lexicon
static std::uint32_t writeTier(const InvertedMap& index, Lexicon& lexicon,
                               const std::string& outDir, Tier tier, int barrelID) {
    std::string binPath = barrelFile(outDir, tier, barrelID, "bin");
    std::string idxPath = barrelFile(outDir, tier, barrelID, "idx");

    if (!writeInverted(index, binPath, idxPath)) {
        throw std::runtime_error("cannot write " + binPath);
    }

    std::vector<IndexEntry> entries;

    if (!readIdx(idxPath, entries)) {
        throw std::runtime_error("cannot read " + idxPath);
    }

    storeOffsets(lexicon, entries, tier);

    return static_cast<std::uint32_t>(entries.size());
}


// I made this to run pass 3 one inverted barrel at a time, so memory stays small
std::uint32_t buildInvertedIndex(const ForwardIndex& forward, Lexicon& lexicon,
                                 const BarrelMap& barrelMap, const std::string& outDir) {
    std::filesystem::create_directories(outDir);

    barrelMap.assignTo(lexicon);

    std::uint32_t wordsWritten = 0;

    for (int barrelID = 0; barrelID < barrelMap.numBarrels(); barrelID++) {
        std::uint32_t firstWord = barrelMap.firstWord(barrelID);
        std::uint32_t endWord = barrelMap.endWord(barrelID);

        if (firstWord == endWord) {
            continue;
        }

        InvertedMap index;

        // the forward barrels have equal ranges, so only the ones that touch this range are read
        int firstForward = forward.barrelOf(firstWord);
        int lastForward = forward.barrelOf(endWord - 1);

        for (int forwardID = firstForward; forwardID <= lastForward; forwardID++) {
            for (const DocRecord& record : forward.readBarrel(forwardID)) {
                for (const WordEntry& word : record.words) {
                    if (word.wordID >= firstWord && word.wordID < endWord) {
                        addPosting(index, word.wordID, record.docID, word.hits);
                    }
                }
            }
        }

        sortPostings(index);

        wordsWritten += writeTier(index, lexicon, outDir, Tier::Full, barrelID);

        InvertedMap shortIndex = shortTier(index);

        writeTier(shortIndex, lexicon, outDir, Tier::Short, barrelID);
    }

    return wordsWritten;
}
