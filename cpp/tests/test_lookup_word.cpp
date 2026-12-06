#include <gtest/gtest.h>

#include <filesystem>
#include <vector>

#include "../src/lookup_word.hpp"
#include "../src/tiers.hpp"


// I made this test with a fake lexicon: python lives in barrel 3, list has no posting list
TEST(LookupWordTest, FindsPostingsFromTheRightBarrel) {
    std::filesystem::create_directories("test_out");

    Lexicon lexicon;
    std::uint32_t pythonID = lexicon.addWord("python");
    lexicon.addWord("list");

    InvertedMap index;
    addPosting(index, pythonID, 4, {10});
    addPosting(index, pythonID, 1, {5, 6});
    sortPostings(index);

    ASSERT_TRUE(writeInverted(index, barrelFile("test_out", Tier::Full, 3, "bin"),
                              barrelFile("test_out", Tier::Full, 3, "idx")));

    std::vector<IndexEntry> entries;
    ASSERT_TRUE(readIdx(barrelFile("test_out", Tier::Full, 3, "idx"), entries));
    ASSERT_EQ(entries.size(), 1u);

    WordInfo& info = lexicon.info(pythonID);
    info.barrelID = 3;
    info.offset = entries[0].offset;
    info.length = entries[0].length;

    // capital P on purpose, the lookup must lowercase the word
    PostingList found = findPostings(lexicon, "test_out", "Python");

    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0].docID, 1u);
    EXPECT_EQ(found[1].docID, 4u);
    ASSERT_EQ(found[0].hits.size(), 2u);

    EXPECT_TRUE(findPostings(lexicon, "test_out", "java").empty());
    EXPECT_TRUE(findPostings(lexicon, "test_out", "list").empty());
}