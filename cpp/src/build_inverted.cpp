#include "build_inverted.hpp"

#include <filesystem>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "inverted_index.hpp"
#include "tiers.hpp"


// two digit barrel number like 00, 07, 63 so the names match forward_XX.bin
static std::string barrelNumber(int barrelID) {
    std::ostringstream text;
    text << std::setw(2) << std::setfill('0') << barrelID;
    return text.str();
}


// I made this to run pass 3, one barrel at a time so memory stays small
std::uint32_t buildInvertedIndex(const ForwardIndex& forward, Lexicon& lexicon,
                                 const BarrelMap& barrelMap, const std::string& outDir) {
    std::filesystem::create_directories(outDir + "/inverted");

    std::uint32_t wordsWritten = 0;

    for (int barrelID = 0; barrelID < kNumBarrels; barrelID++) {
        std::vector<DocRecord> records = forward.readBarrel(barrelID);

        if (records.empty()) {
            continue;
        }

        std::string number = barrelNumber(barrelID);
        std::string binPath = outDir + "/inverted/inv_" + number + ".bin";
        std::string idxPath = outDir + "/inverted/inv_" + number + ".idx";

        InvertedMap index;

        for (const DocRecord& record : records) {
            for (const WordEntry& word : record.words) {
                addPosting(index, word.wordID, record.docID, word.hits);
            }
        }

        sortPostings(index);

        if (!writeInverted(index, binPath, idxPath)) {
            throw std::runtime_error("cannot write " + binPath);
        }

        std::vector<IndexEntry> entries;
        readIdx(idxPath, entries);

        for (const IndexEntry& entry : entries) {
            WordInfo& info = lexicon.info(entry.wordID);
            info.barrelID = barrelID;
            info.offset = entry.offset;
            info.length = entry.length;
            wordsWritten++;
        }
    }

    return wordsWritten;
}