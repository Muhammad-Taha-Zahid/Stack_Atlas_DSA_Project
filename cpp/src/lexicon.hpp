// lexicon.hpp - word <-> wordID dictionary plus each word's posting-list location.
//
// Owner : Uswa Fatima (575207)
// Input : docs.tsv (pass 1), or an existing lexicon.txt (for --lookup).
// Output: lexicon.txt, one line per word (tab-separated):
//         word  wordID  docFreq  barrelID  offset  length  shortOffset  shortLength
//         offset/length: the word's list in full_BB.bin, shortOffset/shortLength: in
//         short_BB.bin (BB = barrelID). Length 0 = no list in that tier.
//         The last two columns are new in Deliverable 3; a 6-column D2 file still loads.
// Data structures:
//   unordered_map<string, uint32>  word -> wordID      O(1) expected lookup
//   vector<string>                 wordID -> word      O(1), IDs are dense 0..V-1
//   vector<WordInfo>               wordID -> docFreq + location
// Complexity: pass 1 is O(T) for T tokens in the collection; memory O(V) for V words.
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// Where a word's posting lists live. Filled in by pass 3 (inverted index), so one
// lexicon lookup gives barrel + byte offset and no offset table is read at query time.
struct WordInfo {
    std::uint32_t docFreq = 0;      // number of documents containing the word
    std::uint32_t barrelID = 0;
    std::uint64_t offset = 0;       // byte offset of the full posting list in its barrel
    std::uint32_t length = 0;       // byte length of the full posting list
    std::uint64_t shortOffset = 0;  // same for the short (title/tag) barrel
    std::uint32_t shortLength = 0;  // 0 = word never appears in a title or tag
};

class Lexicon {
public:
    static constexpr std::uint32_t kNotFound = 0xFFFFFFFFu;

    std::uint32_t addWord(const std::string& word);       // returns existing or new ID
    std::uint32_t find(const std::string& word) const;    // kNotFound if absent
    std::uint32_t size() const { return static_cast<std::uint32_t>(words_.size()); }
    const std::string& word(std::uint32_t id) const { return words_[id]; }
    WordInfo& info(std::uint32_t id) { return info_[id]; }
    const WordInfo& info(std::uint32_t id) const { return info_[id]; }

    void save(const std::string& path) const;             // writes lexicon.txt
    void load(const std::string& path);                   // reads lexicon.txt

private:
    std::unordered_map<std::string, std::uint32_t> ids_;
    std::vector<std::string> words_;
    std::vector<WordInfo> info_;
};

// PASS 1: read every document, give each new token the next wordID, and count
// in how many documents each word appears.
Lexicon buildLexicon(const std::string& docsPath);
