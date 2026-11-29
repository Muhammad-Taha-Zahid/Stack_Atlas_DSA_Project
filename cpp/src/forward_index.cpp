// forward_index.cpp - see forward_index.hpp. Owner: Muhammad Taha Zahid (552980)
#include "forward_index.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

#include "doc_reader.hpp"
#include "tokenizer.hpp"

namespace {
// writes one fixed-size value to a barrel file
template <typename T>
void writeValue(std::ofstream& out, T value) {
    out.write(reinterpret_cast<const char*>(&value), sizeof(T));
}

// reads one fixed-size value from a barrel file, false if the file ended
template <typename T>
bool readValue(std::ifstream& in, T& value) {
    in.read(reinterpret_cast<char*>(&value), sizeof(T));
    return static_cast<bool>(in);
}
}  // namespace

ForwardIndex::ForwardIndex(const std::string& outDir, std::uint32_t vocabSize)
    : outDir_(outDir), vocabSize_(vocabSize), barrels_(kNumBarrels) {
    // round up, so wordIDs 0..vocabSize-1 always land in barrels 0..63
    wordsPerBarrel_ = (vocabSize_ + kNumBarrels - 1) / kNumBarrels;
    if (wordsPerBarrel_ < 1) wordsPerBarrel_ = 1;
}

std::string ForwardIndex::barrelPath(int barrelID) const {
    std::string number = std::to_string(barrelID);
    if (barrelID < 10) number = "0" + number;           // barrel 5 -> forward_05.bin
    return outDir_ + "/forward_" + number + ".bin";
}

int ForwardIndex::barrelOf(std::uint32_t wordID) const {
    std::uint32_t barrel = wordID / wordsPerBarrel_;
    if (barrel >= static_cast<std::uint32_t>(kNumBarrels)) barrel = kNumBarrels - 1;   // safety
    return static_cast<int>(barrel);
}

void ForwardIndex::open() {
    for (int b = 0; b < kNumBarrels; ++b) {
        barrels_[b].open(barrelPath(b), std::ios::binary | std::ios::trunc);
        if (!barrels_[b].is_open()) {
            std::string path = barrelPath(b);
            close();
            throw std::runtime_error("cannot write " + path + " (does the folder exist?)");
        }
    }
    opened_ = true;
}

void ForwardIndex::addDocument(std::uint32_t docID, std::vector<WordHit>& occurrences) {
    if (!opened_) throw std::runtime_error("ForwardIndex: call open() before addDocument()");

    // drop words that are not in the lexicon
    occurrences.erase(std::remove_if(occurrences.begin(), occurrences.end(),
                                     [](const WordHit& w) { return w.wordID == Lexicon::kNotFound; }),
                      occurrences.end());
    if (occurrences.empty()) return;

    // sorted by wordID, then hit; all words of one barrel end up next to each other
    std::sort(occurrences.begin(), occurrences.end(), [](const WordHit& a, const WordHit& b) {
        if (a.wordID != b.wordID) return a.wordID < b.wordID;
        return a.hit < b.hit;
    });

    std::size_t i = 0;
    while (i < occurrences.size()) {
        int barrel = barrelOf(occurrences[i].wordID);

        // find the end of this barrel's block and count its distinct words
        std::size_t end = i;
        std::uint32_t distinct = 0;
        while (end < occurrences.size() && barrelOf(occurrences[end].wordID) == barrel) {
            if (end == i || occurrences[end].wordID != occurrences[end - 1].wordID) ++distinct;
            ++end;
        }

        // document header for this barrel
        writeValue<std::uint32_t>(barrels_[barrel], docID);
        writeValue<std::uint32_t>(barrels_[barrel], distinct);

        // one entry per word: wordID, number of hits, hits
        std::size_t j = i;
        while (j < end) {
            std::size_t k = j;
            while (k < end && occurrences[k].wordID == occurrences[j].wordID) ++k;
            std::size_t numHits = std::min(k - j, kMaxHitsPerWord);   // must fit in 2 bytes

            writeValue<std::uint32_t>(barrels_[barrel], occurrences[j].wordID);
            writeValue<std::uint16_t>(barrels_[barrel], static_cast<std::uint16_t>(numHits));
            for (std::size_t m = j; m < j + numHits; ++m)
                writeValue<std::uint16_t>(barrels_[barrel], occurrences[m].hit);

            hitCount_ += numHits;
            j = k;
        }
        i = end;
    }
    ++docCount_;
}

void ForwardIndex::close() {
    for (std::ofstream& barrel : barrels_) {
        if (barrel.is_open()) barrel.close();
    }
    opened_ = false;
}

std::vector<DocRecord> ForwardIndex::readBarrel(int barrelID) const {
    std::vector<DocRecord> records;
    std::ifstream in(barrelPath(barrelID), std::ios::binary);
    if (!in) return records;                  // missing barrel = empty barrel

    DocRecord record;
    std::uint32_t numWords = 0;
    while (readValue(in, record.docID) && readValue(in, numWords)) {
        record.words.clear();
        bool complete = true;
        for (std::uint32_t w = 0; w < numWords && complete; ++w) {
            WordEntry entry;
            std::uint16_t numHits = 0;
            complete = readValue(in, entry.wordID) && readValue(in, numHits);
            if (!complete) break;
            entry.hits.resize(numHits);
            if (numHits > 0) {
                in.read(reinterpret_cast<char*>(entry.hits.data()), numHits * sizeof(Hit));
                complete = static_cast<bool>(in);
            }
            record.words.push_back(entry);
        }
        if (!complete) break;                 // file ends in the middle of a record, ignore it
        records.push_back(record);
    }
    return records;
}

void ForwardIndex::printBarrel(int barrelID, int maxDocs) const {
    std::uint32_t first = static_cast<std::uint32_t>(barrelID) * wordsPerBarrel_;
    std::uint32_t last = std::min((static_cast<std::uint32_t>(barrelID) + 1) * wordsPerBarrel_,
                                  vocabSize_) - 1;
    std::cout << "Barrel " << barrelID << " (wordIDs " << first << " to " << last << "):\n";

    std::vector<DocRecord> records = readBarrel(barrelID);
    if (records.empty()) std::cout << "-\n";
    for (int d = 0; d < static_cast<int>(records.size()) && d < maxDocs; ++d) {
        std::cout << "[doc " << records[d].docID << "]\n";
        for (const WordEntry& entry : records[d].words) {
            std::cout << "  word " << entry.wordID << " ->";
            for (Hit hit : entry.hits)
                std::cout << " (" << fieldName(hitField(hit)) << "," << hitPosition(hit) << ")";
            std::cout << "\n";
        }
    }
}

std::uint32_t buildForwardIndex(const std::string& docsPath, Lexicon& lexicon,
                                const std::string& outDir) {
    ForwardIndex forward(outDir, lexicon.size());
    forward.open();

    DocReader reader(docsPath);
    Document doc;
    std::vector<WordHit> occurrences;
    while (reader.next(doc)) {
        occurrences.clear();
        for (int f = 0; f < kNumFields; ++f) {
            std::vector<std::string> tokens = tokenize(doc.fields[f]);
            // position = index of the token inside its field, same tokenizer as pass 1
            for (std::size_t position = 0; position < tokens.size(); ++position) {
                occurrences.push_back({lexicon.find(tokens[position]),
                                       packHit(static_cast<Field>(f),
                                               static_cast<std::uint32_t>(position))});
            }
        }
        forward.addDocument(doc.docID, occurrences);
    }
    forward.close();

    // pass 3 needs to know where each word lives, so tell the lexicon its barrel
    for (std::uint32_t id = 0; id < lexicon.size(); ++id)
        lexicon.info(id).barrelID = static_cast<std::uint32_t>(forward.barrelOf(id));

    return forward.docCount();
}
