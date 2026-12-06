// test_barrels.cpp - balanced barrel boundaries and barrels.txt.
// Owner: Uswa Fatima (575207)
#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <vector>

#include "barrels.hpp"
#include "lexicon.hpp"

namespace {
// a lexicon whose word i has docFreq freqs[i]
Lexicon makeLexicon(const std::vector<std::uint32_t>& freqs) {
    Lexicon lex;
    for (std::size_t i = 0; i < freqs.size(); ++i) {
        std::uint32_t id = lex.addWord("w" + std::to_string(i));
        lex.info(id).docFreq = freqs[i];
    }
    return lex;
}

// skewed like real data: the first words (seen first) are the most common
std::vector<std::uint32_t> skewedFreqs(std::uint32_t words) {
    std::vector<std::uint32_t> freqs;
    for (std::uint32_t i = 0; i < words; ++i) freqs.push_back(1000 / (i + 1) + 1);
    return freqs;
}

// every wordID is in exactly one barrel and barrels follow each other
void expectFullCover(const BarrelMap& map, std::uint32_t V) {
    EXPECT_EQ(map.firstWord(0), 0u);
    EXPECT_EQ(map.endWord(map.numBarrels() - 1), V);
    for (int b = 0; b + 1 < map.numBarrels(); ++b) EXPECT_EQ(map.endWord(b), map.firstWord(b + 1));
    for (std::uint32_t id = 0; id < V; ++id) {
        int b = map.barrelOf(id);
        ASSERT_GE(b, 0);
        EXPECT_GE(id, map.firstWord(b));
        EXPECT_LT(id, map.endWord(b));
    }
}
}  // namespace

TEST(Barrels, BalancedCoversEveryWord) {
    Lexicon lex = makeLexicon(skewedFreqs(5000));
    BarrelMap map = BarrelMap::balanced(lex, 64);
    EXPECT_EQ(map.numBarrels(), 64);
    expectFullCover(map, lex.size());
    EXPECT_EQ(map.barrelOf(lex.size()), -1);   // outside the lexicon
}

TEST(Barrels, BalancedIsMuchFlatterThanEqualRanges) {
    // early words are common, later ones rare, but no single word is bigger than a barrel
    std::vector<std::uint32_t> freqs;
    for (std::uint32_t i = 0; i < 5000; ++i) freqs.push_back(100 - i / 60);
    Lexicon lex = makeLexicon(freqs);
    BarrelMap equal = BarrelMap::equalRanges(lex, 64);
    BarrelMap balanced = BarrelMap::balanced(lex, 64);

    std::uint64_t total = 0;
    for (int b = 0; b < 64; ++b) total += balanced.postings(b);
    std::uint64_t average = total / 64;
    // every barrel stays within 2x of the average
    EXPECT_LE(balanced.largestBarrel(), 2 * average);
    EXPECT_LT(balanced.largestBarrel(), equal.largestBarrel());
}

TEST(Barrels, PostingCountsAddUp) {
    Lexicon lex = makeLexicon(skewedFreqs(300));
    BarrelMap map = BarrelMap::balanced(lex, 64);
    std::uint64_t expected = 0, got = 0;
    for (std::uint32_t id = 0; id < lex.size(); ++id) expected += lex.info(id).docFreq;
    for (int b = 0; b < map.numBarrels(); ++b) got += map.postings(b);
    EXPECT_EQ(got, expected);
}

TEST(Barrels, OneHugeWordGetsItsOwnBarrel) {
    std::vector<std::uint32_t> freqs(200, 1);
    freqs[0] = 100000;                         // like "the": in every document
    Lexicon lex = makeLexicon(freqs);
    BarrelMap map = BarrelMap::balanced(lex, 8);
    expectFullCover(map, lex.size());
    EXPECT_EQ(map.endWord(0), 1u);              // barrel 0 holds only the huge word
}

TEST(Barrels, FewerWordsThanBarrels) {
    Lexicon lex = makeLexicon({5, 3, 1});
    BarrelMap map = BarrelMap::balanced(lex, 64);
    EXPECT_EQ(map.numBarrels(), 64);
    expectFullCover(map, 3);                    // some barrels are empty, nothing is lost
}

TEST(Barrels, EqualRangesMatchDeliverable2) {
    Lexicon lex = makeLexicon(skewedFreqs(1711));
    BarrelMap map = BarrelMap::equalRanges(lex, 64);
    std::uint32_t width = (1711 + 63) / 64;     // W = ceil(V / 64), as in ForwardIndex
    for (std::uint32_t id = 0; id < lex.size(); ++id)
        EXPECT_EQ(map.barrelOf(id), static_cast<int>(id / width));
}

TEST(Barrels, AssignToFillsLexiconBarrelIDs) {
    Lexicon lex = makeLexicon(skewedFreqs(500));
    BarrelMap map = BarrelMap::balanced(lex, 16);
    map.assignTo(lex);
    for (std::uint32_t id = 0; id < lex.size(); ++id)
        EXPECT_EQ(lex.info(id).barrelID, static_cast<std::uint32_t>(map.barrelOf(id)));
}

TEST(Barrels, SaveAndLoadRoundTrip) {
    Lexicon lex = makeLexicon(skewedFreqs(700));
    BarrelMap saved = BarrelMap::balanced(lex, 64);
    saved.save("test_barrels.txt");

    BarrelMap loaded;
    loaded.load("test_barrels.txt");
    ASSERT_EQ(loaded.numBarrels(), 64);
    for (int b = 0; b < 64; ++b) {
        EXPECT_EQ(loaded.firstWord(b), saved.firstWord(b));
        EXPECT_EQ(loaded.endWord(b), saved.endWord(b));
        EXPECT_EQ(loaded.postings(b), saved.postings(b));
    }
    std::remove("test_barrels.txt");
}
