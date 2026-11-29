#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>

#include "../src/forward_index.hpp"
#include "../src/hits.hpp"
#include "../src/lexicon.hpp"

// deletes the files these tests create in the working directory
static void removeTestFiles() {
    for (int b = 0; b < kNumBarrels; b++) {
        std::string number = std::to_string(b);
        if (b < 10) number = "0" + number;
        std::remove(("forward_" + number + ".bin").c_str());
    }
    std::remove("test_docs.tsv");
}

// finds the entry of one word inside one document record, nullptr if the word is not there
static const WordEntry* findWord(const DocRecord& record, std::uint32_t wordID) {
    for (const WordEntry& entry : record.words) {
        if (entry.wordID == wordID) return &entry;
    }
    return nullptr;
}


TEST(HitsTest, PackAndUnpack) {
    Hit hit = packHit(Field::Answer, 1234);
    EXPECT_EQ(hitField(hit), Field::Answer);
    EXPECT_EQ(hitPosition(hit), 1234u);
}

TEST(HitsTest, LargestPositionIsKept) {
    Hit hit = packHit(Field::Code, 8191);
    EXPECT_EQ(hitField(hit), Field::Code);
    EXPECT_EQ(hitPosition(hit), 8191u);
}

TEST(HitsTest, LongPositionIsCappedAndDoesNotChangeTheField) {
    Hit hit = packHit(Field::Title, 50000);
    EXPECT_EQ(hitField(hit), Field::Title);
    EXPECT_EQ(hitPosition(hit), 8191u);
}

TEST(HitsTest, HitIsTwoBytes) {
    EXPECT_EQ(sizeof(Hit), 2u);
}

TEST(HitsTest, SortingHitsGroupsThemByFieldThenPosition) {
    EXPECT_LT(packHit(Field::Title, 8191), packHit(Field::Tag, 0));
    EXPECT_LT(packHit(Field::Question, 3), packHit(Field::Question, 4));
}


TEST(ForwardIndexTest, BarrelsCoverTheWholeLexiconInOrder) {
    ForwardIndex forward(".", 1024);    // 16 words per barrel
    EXPECT_EQ(forward.barrelOf(0), 0);
    EXPECT_EQ(forward.barrelOf(15), 0);
    EXPECT_EQ(forward.barrelOf(16), 1);
    EXPECT_EQ(forward.barrelOf(1023), kNumBarrels - 1);

    int previous = 0;
    for (std::uint32_t w = 0; w < 1024; w++) {
        EXPECT_GE(forward.barrelOf(w), previous);
        previous = forward.barrelOf(w);
    }
}

TEST(ForwardIndexTest, WriteThenReadGivesSameData) {
    ForwardIndex forward(".", 640);     // 10 words per barrel
    forward.open();

    // word 3 and word 25 live in different barrels, word 3 appears twice
    std::vector<WordHit> doc = {
        {25, packHit(Field::Answer, 7)},
        {3, packHit(Field::Question, 12)},
        {3, packHit(Field::Title, 0)},
    };
    forward.addDocument(42, doc);
    forward.close();

    EXPECT_EQ(forward.docCount(), 1u);
    EXPECT_EQ(forward.hitCount(), 3u);

    std::vector<DocRecord> first = forward.readBarrel(forward.barrelOf(3));
    ASSERT_EQ(first.size(), 1u);
    EXPECT_EQ(first[0].docID, 42u);
    ASSERT_EQ(first[0].words.size(), 1u);
    EXPECT_EQ(first[0].words[0].wordID, 3u);
    ASSERT_EQ(first[0].words[0].hits.size(), 2u);
    // hits are sorted, title comes before question
    EXPECT_EQ(hitField(first[0].words[0].hits[0]), Field::Title);
    EXPECT_EQ(hitField(first[0].words[0].hits[1]), Field::Question);
    EXPECT_EQ(hitPosition(first[0].words[0].hits[1]), 12u);

    std::vector<DocRecord> second = forward.readBarrel(forward.barrelOf(25));
    ASSERT_EQ(second.size(), 1u);
    EXPECT_EQ(second[0].words[0].wordID, 25u);
    removeTestFiles();
}

TEST(ForwardIndexTest, FileSizeMatchesTheDocumentedFormat) {
    ForwardIndex forward(".", 640);
    forward.open();
    std::vector<WordHit> doc = {{3, packHit(Field::Question, 12)}, {3, packHit(Field::Title, 0)}};
    forward.addDocument(42, doc);
    forward.close();

    // docID 4 + numWords 4 + wordID 4 + numHits 2 + 2 hits * 2 = 18 bytes
    std::ifstream file("forward_00.bin", std::ios::binary | std::ios::ate);
    ASSERT_TRUE(file.good());
    EXPECT_EQ(static_cast<int>(file.tellg()), 18);
    removeTestFiles();
}

TEST(ForwardIndexTest, DocumentsKeepTheOrderTheyWereAdded) {
    ForwardIndex forward(".", 640);
    forward.open();
    for (std::uint32_t docID = 10; docID < 15; docID++) {
        std::vector<WordHit> doc = {{1, packHit(Field::Tag, docID)}};
        forward.addDocument(docID, doc);
    }
    forward.close();

    std::vector<DocRecord> records = forward.readBarrel(forward.barrelOf(1));
    ASSERT_EQ(records.size(), 5u);
    for (std::uint32_t i = 0; i < 5; i++) EXPECT_EQ(records[i].docID, 10 + i);
    removeTestFiles();
}

TEST(ForwardIndexTest, UnknownWordsAreSkipped) {
    ForwardIndex forward(".", 640);
    forward.open();
    std::vector<WordHit> doc = {
        {Lexicon::kNotFound, packHit(Field::Title, 0)},
        {5, packHit(Field::Title, 1)},
    };
    forward.addDocument(7, doc);
    forward.close();

    EXPECT_EQ(forward.hitCount(), 1u);
    removeTestFiles();
}

TEST(ForwardIndexTest, DocumentWithoutKnownWordsIsNotCounted) {
    ForwardIndex forward(".", 640);
    forward.open();
    std::vector<WordHit> doc = {{Lexicon::kNotFound, packHit(Field::Title, 0)}};
    forward.addDocument(7, doc);
    forward.close();

    EXPECT_EQ(forward.docCount(), 0u);
    removeTestFiles();
}

TEST(ForwardIndexTest, AddDocumentBeforeOpenThrows) {
    ForwardIndex forward(".", 640);
    std::vector<WordHit> doc = {{5, packHit(Field::Title, 1)}};
    EXPECT_THROW(forward.addDocument(1, doc), std::runtime_error);
}

TEST(ForwardIndexTest, OpenInMissingFolderThrows) {
    ForwardIndex forward("this_folder_does_not_exist", 640);
    EXPECT_THROW(forward.open(), std::runtime_error);
}

TEST(ForwardIndexTest, MissingBarrelReadsAsEmpty) {
    removeTestFiles();
    ForwardIndex forward(".", 640);
    EXPECT_TRUE(forward.readBarrel(3).empty());
}

TEST(ForwardIndexTest, OpeningAgainEmptiesOldBarrels) {
    ForwardIndex forward(".", 640);
    forward.open();
    std::vector<WordHit> doc = {{5, packHit(Field::Title, 1)}};
    forward.addDocument(1, doc);
    forward.close();

    forward.open();                     // starts a fresh build
    forward.close();
    EXPECT_TRUE(forward.readBarrel(forward.barrelOf(5)).empty());
    removeTestFiles();
}


// I made this small docs.tsv by hand, 12 columns like prepare_data.py writes it:
// docID, site, score, viewCount, answerCount, hasAccepted, creationDate,
// title, tags, questionText, answerText, codeText
static void writeSmallDocs() {
    std::ofstream out("test_docs.tsv", std::ios::binary);
    out << "docID\tsite\tscore\tviewCount\tanswerCount\thasAccepted\tcreationDate"
           "\ttitle\ttags\tquestionText\tanswerText\tcodeText\n";
    out << "1\tcs\t5\t10\t1\t1\t2020-01-01\tHash tables\thash\tWhat is a hash table\tIt maps keys\tint x\n";
    out << "2\tcs\t2\t4\t0\t0\t2020-01-02\tTrees\ttree\tWhat is a tree\t\t\n";
}

TEST(BuildForwardIndexTest, EndToEndFromDocsTsv) {
    writeSmallDocs();
    Lexicon lexicon = buildLexicon("test_docs.tsv");               // pass 1
    ASSERT_NE(lexicon.find("hash"), Lexicon::kNotFound);

    EXPECT_EQ(buildForwardIndex("test_docs.tsv", lexicon, "."), 2u);   // pass 2

    ForwardIndex forward(".", lexicon.size());
    std::uint32_t hashID = lexicon.find("hash");
    std::uint32_t treeID = lexicon.find("tree");

    // the lexicon now knows each word's barrel
    EXPECT_EQ(lexicon.info(hashID).barrelID, static_cast<std::uint32_t>(forward.barrelOf(hashID)));

    // "hash": title 0, tag 0, question 3 ("what is a hash table") in doc 1 only
    std::vector<DocRecord> records = forward.readBarrel(forward.barrelOf(hashID));
    const WordEntry* hash = nullptr;
    for (const DocRecord& record : records) {
        if (record.docID == 1) hash = findWord(record, hashID);
        else EXPECT_EQ(findWord(record, hashID), nullptr);     // doc 2 has no "hash"
    }
    ASSERT_NE(hash, nullptr);
    ASSERT_EQ(hash->hits.size(), 3u);
    EXPECT_EQ(hash->hits[0], packHit(Field::Title, 0));
    EXPECT_EQ(hash->hits[1], packHit(Field::Tag, 0));
    EXPECT_EQ(hash->hits[2], packHit(Field::Question, 3));

    // "tree" is in doc 2 (tag 0, question 3) and nowhere in doc 1; the title has "trees",
    // a different word because there is no stemming
    records = forward.readBarrel(forward.barrelOf(treeID));
    bool foundInDoc2 = false;
    for (const DocRecord& record : records) {
        const WordEntry* tree = findWord(record, treeID);
        if (record.docID == 2) {
            ASSERT_NE(tree, nullptr);
            ASSERT_EQ(tree->hits.size(), 2u);
            EXPECT_EQ(tree->hits[0], packHit(Field::Tag, 0));
            EXPECT_EQ(tree->hits[1], packHit(Field::Question, 3));
            foundInDoc2 = true;
        } else {
            EXPECT_EQ(tree, nullptr);
        }
    }
    EXPECT_TRUE(foundInDoc2);
    removeTestFiles();
}
