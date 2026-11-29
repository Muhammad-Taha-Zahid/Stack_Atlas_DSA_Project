// forward_index.hpp - document -> words, split into 64 barrels by wordID range.
//
// Owner : Muhammad Taha Zahid (552980)
// Input : docs.tsv + the lexicon from pass 1 (buildForwardIndex), or forward_XX.bin (readBarrel)
// Output: output/forward_00.bin ... forward_63.bin, native byte order, no padding.
//         For every document that has at least one word in the barrel:
//           uint32 docID | uint32 numWords |
//           numWords x { uint32 wordID | uint16 numHits | numHits x uint16 hit }
//         words are sorted by wordID, hits are sorted (field first, then position).
// Why   : pass 3 inverts one barrel at a time, so memory stays bounded to one barrel.
//         Documents are written straight to disk, so pass 2 does not grow with the dataset.
// Complexity: addDocument is O(n log n) for n hits in the document;
//         readBarrel is O(size of the barrel).
#pragma once
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "hits.hpp"
#include "lexicon.hpp"

constexpr int kNumBarrels = 64;
constexpr std::size_t kMaxHitsPerWord = 65535;   // numHits is stored in 2 bytes, extra hits are dropped

// one occurrence of a word in a document, this is what pass 2 hands to addDocument
struct WordHit {
    std::uint32_t wordID;     // Lexicon::kNotFound = word not in the lexicon, skipped
    Hit hit;
};

// a word with all its hits in one document (same shape as Posting in inverted_index.hpp,
// so pass 3 can call addPosting(index, word.wordID, record.docID, word.hits) directly)
struct WordEntry {
    std::uint32_t wordID = 0;
    std::vector<Hit> hits;
};

// the part of one document that falls into one barrel
struct DocRecord {
    std::uint32_t docID = 0;
    std::vector<WordEntry> words;    // sorted by wordID
};

class ForwardIndex {
public:
    ForwardIndex(const std::string& outDir, std::uint32_t vocabSize);

    // barrel that stores a word, wordIDs 0..V-1 are cut into 64 equal ranges
    int barrelOf(std::uint32_t wordID) const;

    void open();                                  // creates or empties all 64 files, throws on failure
    void addDocument(std::uint32_t docID, std::vector<WordHit>& occurrences);   // sorts the vector
    void close();                                 // flushes and closes all files

    // reads one whole barrel back into memory (used by pass 3); missing file = empty barrel
    std::vector<DocRecord> readBarrel(int barrelID) const;

    // prints the first maxDocs documents of a barrel, for debugging and --lookup
    void printBarrel(int barrelID, int maxDocs) const;

    std::uint32_t docCount() const { return docCount_; }
    std::uint64_t hitCount() const { return hitCount_; }

private:
    std::string barrelPath(int barrelID) const;   // outDir/forward_05.bin

    std::string outDir_;
    std::uint32_t vocabSize_;
    std::uint32_t wordsPerBarrel_;                // size of one wordID range
    std::vector<std::ofstream> barrels_;          // one output stream per barrel
    bool opened_ = false;
    std::uint32_t docCount_ = 0;                  // documents with at least one known word
    std::uint64_t hitCount_ = 0;                  // hits written
};

// PASS 2: read every document again, turn each token into (wordID, hit) and write it
// into the forward barrels. Also fills WordInfo::barrelID for every word in the lexicon,
// so lexicon.txt can be saved afterwards. Returns the number of documents written.
std::uint32_t buildForwardIndex(const std::string& docsPath, Lexicon& lexicon,
                                const std::string& outDir);
