// tiers.hpp - short and full inverted barrels (Deliverable 3, Brin and Page section 4.2.6).
//
// Owner : Uswa Fatima (575207)
// Input : the posting lists of one barrel (InvertedMap from inverted_index.hpp)
// Output: the short tier of that barrel, plus the file names of both tiers
//   full  tier: every hit (title, tag, question, answer, code)
//   short tier: only title and tag hits, documents with none are left out
// Why   : a word in a title or tag is a strong sign the thread is about it. The short
//         barrel is much smaller, so a query reads it first and opens the big full
//         barrel only when the short one gives too few documents.
// Sort  : both tiers keep postings sorted by docID (needed to intersect lists of several
//         query words with one merge, O(n + m)). Hits inside a posting stay sorted.
// Complexity: shortTier is O(H) for H hits in the barrel; storeOffsets is O(entries).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "hits.hpp"
#include "inverted_index.hpp"
#include "lexicon.hpp"

enum class Tier { Short, Full };

// true for hits that go into the short barrel (title or tag)
bool isShortHit(Hit hit);

// keeps only title/tag hits; postings and words that end up empty are dropped
PostingList shortPostings(const PostingList& full);
InvertedMap shortTier(const InvertedMap& full);

// file of one tier of one barrel, e.g. dir/short_05.bin or dir/full_05.idx
std::string barrelFile(const std::string& dir, Tier tier, int barrel, const std::string& ext);

// copies each word's (offset, length) from a tier's offset table into the lexicon:
// Full -> WordInfo::offset/length, Short -> WordInfo::shortOffset/shortLength
void storeOffsets(Lexicon& lexicon, const std::vector<IndexEntry>& entries, Tier tier);
