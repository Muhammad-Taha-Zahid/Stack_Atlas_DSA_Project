#include <gtest/gtest.h>

#include "../src/inverted_index.hpp"


// I made this small example by hand: word 5 is python, word 9 is list, word 2 is tree
static InvertedMap buildSmallExample() {
    InvertedMap index;

    addPosting(index, 5, 3, {30});
    addPosting(index, 5, 1, {10, 11});
    addPosting(index, 5, 2, {20});

    addPosting(index, 9, 3, {31});
    addPosting(index, 9, 1, {12});

    addPosting(index, 2, 2, {21});

    return index;
}


TEST(InvertedIndexTest, PostingsAreSortedByDocID) {
    InvertedMap index = buildSmallExample();
    sortPostings(index);

    PostingList& pythonList = index[5];

    ASSERT_EQ(pythonList.size(), 3u);
    EXPECT_EQ(pythonList[0].docID, 1u);
    EXPECT_EQ(pythonList[1].docID, 2u);
    EXPECT_EQ(pythonList[2].docID, 3u);
}


TEST(InvertedIndexTest, WriteThenReadGivesSameData) {
    InvertedMap index = buildSmallExample();
    sortPostings(index);

    ASSERT_TRUE(writeInverted(index, "test_inverted.bin", "test_inverted.idx"));

    std::vector<IndexEntry> entries;
    ASSERT_TRUE(readIdx("test_inverted.idx", entries));
    ASSERT_EQ(entries.size(), 3u);

    // map order is wordID order, so the entries must be 2, 5, 9
    EXPECT_EQ(entries[0].wordID, 2u);
    EXPECT_EQ(entries[1].wordID, 5u);
    EXPECT_EQ(entries[2].wordID, 9u);

    PostingList pythonList = lookupWord("test_inverted.bin", entries[1]);

    ASSERT_EQ(pythonList.size(), 3u);
    EXPECT_EQ(pythonList[0].docID, 1u);
    ASSERT_EQ(pythonList[0].hits.size(), 2u);
    EXPECT_EQ(pythonList[0].hits[0], 10);
    EXPECT_EQ(pythonList[0].hits[1], 11);
    EXPECT_EQ(pythonList[2].docID, 3u);
}


TEST(InvertedIndexTest, FirstAndLastWordLookupWork) {
    InvertedMap index = buildSmallExample();
    sortPostings(index);

    ASSERT_TRUE(writeInverted(index, "test_inverted.bin", "test_inverted.idx"));

    std::vector<IndexEntry> entries;
    ASSERT_TRUE(readIdx("test_inverted.idx", entries));
    ASSERT_EQ(entries.size(), 3u);

    // tree is the first block in the file, so its offset must be 0
    EXPECT_EQ(entries[0].offset, 0u);

    PostingList treeList = lookupWord("test_inverted.bin", entries[0]);
    ASSERT_EQ(treeList.size(), 1u);
    EXPECT_EQ(treeList[0].docID, 2u);
    EXPECT_EQ(treeList[0].hits[0], 21);

    // list is the last block, it appears in docs 1 and 3
    PostingList listList = lookupWord("test_inverted.bin", entries[2]);
    ASSERT_EQ(listList.size(), 2u);
    EXPECT_EQ(listList[0].docID, 1u);
    EXPECT_EQ(listList[1].docID, 3u);
    EXPECT_EQ(listList[1].hits[0], 31);
}