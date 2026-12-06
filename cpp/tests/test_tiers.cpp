// test_tiers.cpp - short/full tier split and the new lexicon columns.
// Owner: Uswa Fatima (575207)
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>

#include "hits.hpp"
#include "lexicon.hpp"
#include "tiers.hpp"

namespace {
Posting makePosting(std::uint32_t docID, std::vector<Hit> hits) {
    Posting p;
    p.docID = docID;
    p.hits = std::move(hits);
    return p;
}
}  // namespace

TEST(Tiers, ShortHitsAreTitleAndTagOnly) {
    EXPECT_TRUE(isShortHit(packHit(Field::Title, 3)));
    EXPECT_TRUE(isShortHit(packHit(Field::Tag, 0)));
    EXPECT_FALSE(isShortHit(packHit(Field::Question, 0)));
    EXPECT_FALSE(isShortHit(packHit(Field::Answer, 8191)));
    EXPECT_FALSE(isShortHit(packHit(Field::Code, 1)));
}

TEST(Tiers, ShortTierKeepsOnlyTitleTagHitsInDocOrder) {
    InvertedMap full;
    full[7] = {makePosting(2, {packHit(Field::Title, 0), packHit(Field::Answer, 4)}),
               makePosting(5, {packHit(Field::Question, 1)}),                 // no short hit
               makePosting(9, {packHit(Field::Tag, 0), packHit(Field::Code, 2)})};
    full[8] = {makePosting(1, {packHit(Field::Answer, 0)})};                  // word never short

    InvertedMap shortMap = shortTier(full);
    ASSERT_EQ(shortMap.size(), 1u);
    ASSERT_EQ(shortMap.count(8), 0u);
    const PostingList& list = shortMap.at(7);
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].docID, 2u);
    EXPECT_EQ(list[0].hits, (std::vector<std::uint16_t>{packHit(Field::Title, 0)}));
    EXPECT_EQ(list[1].docID, 9u);
    EXPECT_EQ(list[1].hits, (std::vector<std::uint16_t>{packHit(Field::Tag, 0)}));
    EXPECT_EQ(full.at(7).size(), 3u);           // the full tier is not changed
}

TEST(Tiers, BarrelFileNames) {
    EXPECT_EQ(barrelFile("idx", Tier::Short, 5, "bin"), "idx/short_05.bin");
    EXPECT_EQ(barrelFile("idx", Tier::Full, 63, "idx"), "idx/full_63.idx");
}

TEST(Tiers, StoreOffsetsFillsTheRightColumns) {
    Lexicon lex;
    lex.addWord("tree");
    lex.addWord("hash");
    storeOffsets(lex, {{1, 400, 30}}, Tier::Full);
    storeOffsets(lex, {{1, 12, 10}}, Tier::Short);
    EXPECT_EQ(lex.info(1).offset, 400u);
    EXPECT_EQ(lex.info(1).length, 30u);
    EXPECT_EQ(lex.info(1).shortOffset, 12u);
    EXPECT_EQ(lex.info(1).shortLength, 10u);
    EXPECT_EQ(lex.info(0).length, 0u);          // untouched word
}

TEST(LexiconFile, SaveAndLoadEightColumns) {
    Lexicon lex;
    lex.addWord("tree");
    WordInfo& w = lex.info(0);
    w.docFreq = 4; w.barrelID = 2; w.offset = 100; w.length = 40;
    w.shortOffset = 8; w.shortLength = 14;
    lex.save("test_lexicon8.txt");

    Lexicon loaded;
    loaded.load("test_lexicon8.txt");
    ASSERT_EQ(loaded.find("tree"), 0u);
    const WordInfo& r = loaded.info(0);
    EXPECT_EQ(r.docFreq, 4u);
    EXPECT_EQ(r.barrelID, 2u);
    EXPECT_EQ(r.offset, 100u);
    EXPECT_EQ(r.length, 40u);
    EXPECT_EQ(r.shortOffset, 8u);
    EXPECT_EQ(r.shortLength, 14u);
    std::remove("test_lexicon8.txt");
}

TEST(LexiconFile, OldSixColumnFileStillLoads) {
    {
        std::ofstream out("test_lexicon6.txt");
        out << "# word\twordID\tdocFreq\tbarrelID\toffset\tlength\n"
            << "tree\t0\t4\t2\t100\t40\n";
    }
    Lexicon loaded;
    loaded.load("test_lexicon6.txt");
    EXPECT_EQ(loaded.info(0).length, 40u);
    EXPECT_EQ(loaded.info(0).shortOffset, 0u);
    EXPECT_EQ(loaded.info(0).shortLength, 0u);
    std::remove("test_lexicon6.txt");
}
