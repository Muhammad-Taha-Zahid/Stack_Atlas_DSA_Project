// barrels.hpp - decides which wordIDs go into which barrel (Deliverable 3).
//
// Owner : Uswa Fatima (575207)
// Input : the lexicon after pass 1 (every word's docFreq), or an existing barrels.txt
// Output: barrels.txt, one line per barrel:
//         barrelID  firstWordID  endWordID  numWords  postings     (tab-separated)
//         a barrel holds wordIDs firstWordID .. endWordID-1 (end is exclusive)
// Why   : wordIDs are given in first-seen order, so common words ("the", "a", "is")
//         all get small IDs. Equal wordID ranges (Deliverable 2) then make the first
//         barrels huge and the last ones tiny. Here every barrel gets about the same
//         number of postings (sum of docFreq), so each barrel costs about the same to
//         invert in pass 3 and to load at query time.
//         Barrels stay contiguous wordID ranges, so every offset table is still sorted
//         by wordID and binary search keeps working.
// Complexity: balanced() is O(V); barrelOf() is O(log B) with a binary search over
//         B+1 boundaries; memory O(B).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "lexicon.hpp"

class BarrelMap {
public:
    // Deliverable 3: about total postings / numBarrels postings per barrel
    static BarrelMap balanced(const Lexicon& lexicon, int numBarrels);
    // Deliverable 2 behaviour: numBarrels equal wordID ranges (same as ForwardIndex::barrelOf)
    static BarrelMap equalRanges(const Lexicon& lexicon, int numBarrels);

    int barrelOf(std::uint32_t wordID) const;      // -1 if wordID is outside the lexicon
    int numBarrels() const { return static_cast<int>(postings_.size()); }
    std::uint32_t firstWord(int barrel) const { return first_[barrel]; }
    std::uint32_t endWord(int barrel) const { return first_[barrel + 1]; }   // exclusive
    std::uint64_t postings(int barrel) const { return postings_[barrel]; }
    std::uint64_t largestBarrel() const;           // most postings in one barrel

    void assignTo(Lexicon& lexicon) const;         // fills WordInfo::barrelID for every word

    void save(const std::string& path) const;      // writes barrels.txt
    void load(const std::string& path);            // reads barrels.txt

private:
    std::vector<std::uint32_t> first_;    // numBarrels + 1 entries, first_[B] = V
    std::vector<std::uint64_t> postings_; // posting count per barrel
};
