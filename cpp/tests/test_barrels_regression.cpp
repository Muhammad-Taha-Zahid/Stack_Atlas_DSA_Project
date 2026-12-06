#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

#include "../src/barrel_loader.hpp"
#include "../src/barrels.hpp"
#include "../src/build_inverted.hpp"
#include "../src/forward_index.hpp"
#include "../src/inverted_index.hpp"
#include "../src/lexicon.hpp"
#include "../src/lookup_word.hpp"
#include "../src/tiers.hpp"


// Regression test for Deliverable 3: the barrels must give exactly the same posting
// lists as the Deliverable 2 inverted index (one inverted.bin with every word).
// It runs the real pipeline (pass 1, pass 2, pass 3) on data/sample/docs.tsv.

static const std::string kDir = "test_out/barrels_regression";

static std::string sampleDocs() {
    std::filesystem::path here(__FILE__);
    return (here.parent_path().parent_path().parent_path() / "data/sample/docs.tsv").string();
}

static bool samePostings(const PostingList& a, const PostingList& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); i++) {
        if (a[i].docID != b[i].docID || a[i].hits != b[i].hits) return false;
    }
    return true;
}

class BarrelsRegressionTest : public ::testing::Test {
protected:
    Lexicon lexicon;
    InvertedMap d2;                       // Deliverable 2 result, all words in one map
    std::vector<IndexEntry> d2Entries;    // offset table of the single inverted.bin

    void SetUp() override {
        const std::string docs = sampleDocs();
        if (!std::filesystem::exists(docs)) GTEST_SKIP() << "sample data not found: " << docs;

        std::filesystem::remove_all(kDir);
        std::filesystem::create_directories(kDir);

        // pass 1 and pass 2, same as build_index
        lexicon = buildLexicon(docs);
        buildForwardIndex(docs, lexicon, kDir);
        ForwardIndex forward(kDir, lexicon.size());

        // Deliverable 2 pass 3: every forward barrel into one map, one inverted file
        for (int b = 0; b < kNumBarrels; b++) {
            for (const DocRecord& record : forward.readBarrel(b)) {
                for (const WordEntry& word : record.words) {
                    addPosting(d2, word.wordID, record.docID, word.hits);
                }
            }
        }
        sortPostings(d2);
        ASSERT_TRUE(writeInverted(d2, kDir + "/inverted.bin", kDir + "/inverted.idx"));
        ASSERT_TRUE(readIdx(kDir + "/inverted.idx", d2Entries));

        // Deliverable 3 pass 3: balanced barrels with a short and a full tier
        BarrelMap barrelMap = BarrelMap::balanced(lexicon, kNumBarrels);
        buildInvertedIndex(forward, lexicon, barrelMap, kDir);
    }
};


// I made this test to check that no word gained or lost a document or a hit
TEST_F(BarrelsRegressionTest, FullTierMatchesSingleInvertedFile) {
    ASSERT_GT(lexicon.size(), 0u);
    ASSERT_EQ(d2Entries.size(), d2.size());

    for (const IndexEntry& entry : d2Entries) {
        PostingList fromD2File = lookupWord(kDir + "/inverted.bin", entry);
        ASSERT_TRUE(samePostings(fromD2File, d2.at(entry.wordID)))
            << "D2 file is wrong for " << lexicon.word(entry.wordID);

        PostingList fromBarrel = findPostings(lexicon, kDir, lexicon.word(entry.wordID));
        EXPECT_TRUE(samePostings(fromBarrel, fromD2File))
            << "barrel list differs for \"" << lexicon.word(entry.wordID) << "\"";
    }
}


// every word of the lexicon has a list, and docFreq is the length of that list
TEST_F(BarrelsRegressionTest, EveryWordHasItsDocFreq) {
    EXPECT_EQ(d2.size(), lexicon.size());
    for (std::uint32_t id = 0; id < lexicon.size(); id++) {
        ASSERT_TRUE(d2.count(id)) << lexicon.word(id);
        EXPECT_EQ(d2.at(id).size(), lexicon.info(id).docFreq) << lexicon.word(id);
    }
}


// the short tier must be the D2 list with only the title and tag hits kept
TEST_F(BarrelsRegressionTest, ShortTierMatchesTitleAndTagHits) {
    for (const auto& word : d2) {
        PostingList expected = shortPostings(word.second);
        const WordInfo& info = lexicon.info(word.first);

        if (expected.empty()) {
            EXPECT_EQ(info.shortLength, 0u) << lexicon.word(word.first);
            continue;
        }
        IndexEntry entry{word.first, info.shortOffset, info.shortLength};
        std::string path = barrelFile(kDir, Tier::Short, static_cast<int>(info.barrelID), "bin");
        EXPECT_TRUE(samePostings(lookupWord(path, entry), expected))
            << "short list differs for \"" << lexicon.word(word.first) << "\"";
    }
}


// a one-word query opens at most one barrel file per tier
TEST_F(BarrelsRegressionTest, OneWordQueryOpensOneBarrelPerTier) {
    BarrelLoader loader(lexicon, kDir);
    for (std::uint32_t id = 0; id < lexicon.size(); id += 50) {
        loader.load({lexicon.word(id)});
        EXPECT_LE(loader.stats().shortBarrelsOpened, 1) << lexicon.word(id);
        EXPECT_LE(loader.stats().fullBarrelsOpened, 1) << lexicon.word(id);
        EXPECT_GE(loader.stats().barrelsOpened(), 1) << lexicon.word(id);
    }
}
