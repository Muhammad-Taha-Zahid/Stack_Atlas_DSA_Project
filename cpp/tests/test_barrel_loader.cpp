#include <gtest/gtest.h>

#include <filesystem>
#include <set>
#include <sstream>
#include <vector>

#include "../src/barrel_loader.hpp"
#include "../src/build_inverted.hpp"
#include "../src/hits.hpp"


// I made this fixture to build a tiny real index once per test:
//   tree: docs 0 (title), 1 (tag), 2 (answer), 3 (answer)
//   hash: docs 0 (question), 1 (tag), 3 (answer)
//   sort: doc 2 (code only, so it has no short list)
//   heap: in no document
class BarrelLoaderTest : public ::testing::Test {
protected:
    const std::string dir = "test_out/barrel_loader";
    Lexicon lexicon;

    void SetUp() override {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);

        lexicon.addWord("tree");
        lexicon.addWord("hash");
        lexicon.addWord("heap");
        lexicon.addWord("sort");

        ForwardIndex forward(dir, lexicon.size());
        forward.open();

        std::vector<WordHit> doc0 = {{0, packHit(Field::Title, 0)}, {1, packHit(Field::Question, 3)}};
        std::vector<WordHit> doc1 = {{0, packHit(Field::Tag, 0)}, {1, packHit(Field::Tag, 1)}};
        std::vector<WordHit> doc2 = {{0, packHit(Field::Answer, 4)}, {3, packHit(Field::Code, 2)}};
        std::vector<WordHit> doc3 = {{0, packHit(Field::Answer, 1)}, {1, packHit(Field::Answer, 9)}};
        forward.addDocument(0, doc0);
        forward.addDocument(1, doc1);
        forward.addDocument(2, doc2);
        forward.addDocument(3, doc3);
        forward.close();

        lexicon.info(0).docFreq = 4;
        lexicon.info(1).docFreq = 3;
        lexicon.info(3).docFreq = 1;

        BarrelMap barrelMap = BarrelMap::balanced(lexicon, 3);
        buildInvertedIndex(forward, lexicon, barrelMap, dir);
    }
};


TEST_F(BarrelLoaderTest, ShortTierIsEnoughWhenItHasEnoughDocuments) {
    BarrelLoader loader(lexicon, dir, 2);
    QueryLists result = loader.load({"tree"});

    EXPECT_EQ(result.tier, Tier::Short);
    ASSERT_EQ(result.lists.size(), 1u);
    EXPECT_EQ(result.lists[0].size(), 2u);
    EXPECT_EQ(result.commonDocs, 2u);

    EXPECT_EQ(loader.stats().shortBarrelsOpened, 1);
    EXPECT_EQ(loader.stats().fullBarrelsOpened, 0);
    EXPECT_EQ(loader.stats().bytesRead(), lexicon.info(0).shortLength);
}


TEST_F(BarrelLoaderTest, FallsBackToFullTierWhenShortHasTooFew) {
    BarrelLoader loader(lexicon, dir, 3);
    QueryLists result = loader.load({"tree"});

    EXPECT_EQ(result.tier, Tier::Full);
    ASSERT_EQ(result.lists.size(), 1u);
    EXPECT_EQ(result.lists[0].size(), 4u);

    EXPECT_EQ(loader.stats().shortBarrelsOpened, 1);
    EXPECT_EQ(loader.stats().fullBarrelsOpened, 1);
    EXPECT_EQ(loader.stats().bytesRead(), lexicon.info(0).shortLength + lexicon.info(0).length);
}


TEST_F(BarrelLoaderTest, CommonDocumentsOfTwoWords) {
    BarrelLoader shortEnough(lexicon, dir, 1);
    QueryLists shortResult = shortEnough.load({"tree", "hash"});

    // only document 1 has both words in a title or tag
    EXPECT_EQ(shortResult.tier, Tier::Short);
    EXPECT_EQ(shortResult.commonDocs, 1u);

    BarrelLoader needsFull(lexicon, dir, 2);
    QueryLists fullResult = needsFull.load({"tree", "hash"});

    // documents 0, 1 and 3 have both words anywhere
    EXPECT_EQ(fullResult.tier, Tier::Full);
    EXPECT_EQ(fullResult.commonDocs, 3u);
}


TEST_F(BarrelLoaderTest, ReadsOnlyTheBlocksOfTheQueryWords) {
    BarrelLoader loader(lexicon, dir, 100);
    loader.load({"tree", "sort"});

    std::set<std::uint32_t> fullBarrels = {lexicon.info(0).barrelID, lexicon.info(3).barrelID};

    EXPECT_EQ(loader.stats().fullBarrelsOpened, static_cast<int>(fullBarrels.size()));
    EXPECT_EQ(loader.stats().fullBytesRead, lexicon.info(0).length + lexicon.info(3).length);

    // the other words live in the same barrels or others, but their blocks are not read
    EXPECT_LT(loader.stats().fullBytesRead,
              lexicon.info(0).length + lexicon.info(1).length + lexicon.info(3).length);
}


TEST_F(BarrelLoaderTest, WordWithoutShortListGoesToFullTier) {
    BarrelLoader loader(lexicon, dir, 1);
    QueryLists result = loader.load({"sort"});

    EXPECT_EQ(result.tier, Tier::Full);
    ASSERT_EQ(result.lists.size(), 1u);
    ASSERT_EQ(result.lists[0].size(), 1u);
    EXPECT_EQ(result.lists[0][0].docID, 2u);

    // sort has no short block, so no short file was opened
    EXPECT_EQ(loader.stats().shortBarrelsOpened, 0);
    EXPECT_EQ(loader.stats().fullBarrelsOpened, 1);
}


TEST_F(BarrelLoaderTest, UnknownAndRepeatedWords) {
    BarrelLoader loader(lexicon, dir, 1);

    QueryLists result = loader.load({"zzz", "tree", "tree"});
    ASSERT_EQ(result.words.size(), 1u);
    EXPECT_EQ(result.words[0], "tree");

    QueryLists nothing = loader.load({"zzz"});
    EXPECT_TRUE(nothing.words.empty());
    EXPECT_TRUE(nothing.lists.empty());
    EXPECT_EQ(loader.stats().barrelsOpened(), 0);
    EXPECT_EQ(loader.stats().bytesRead(), 0u);
}


TEST_F(BarrelLoaderTest, MissingBarrelFileIsAnError) {
    std::filesystem::remove(barrelFile(dir, Tier::Full, static_cast<int>(lexicon.info(0).barrelID), "bin"));

    BarrelLoader loader(lexicon, dir, 100);
    EXPECT_THROW(loader.load({"tree"}), std::runtime_error);
}


TEST_F(BarrelLoaderTest, StatsAreTextAndResetOnEveryLoad) {
    BarrelLoader loader(lexicon, dir, 2);
    loader.load({"tree"});
    loader.load({"zzz"});

    std::ostringstream text;
    loader.printStats(text);

    EXPECT_EQ(text.str(), "barrels opened: 0 (0 short, 0 full), bytes read: 0 (0 short, 0 full)\n");
}


TEST(CountCommonDocsTest, IntersectsSortedLists) {
    auto makeList = [](std::vector<std::uint32_t> docIDs) {
        PostingList list;

        for (std::uint32_t docID : docIDs) {
            Posting posting;
            posting.docID = docID;
            list.push_back(posting);
        }

        return list;
    };

    EXPECT_EQ(countCommonDocs({}), 0u);
    EXPECT_EQ(countCommonDocs({makeList({1, 3, 5})}), 3u);
    EXPECT_EQ(countCommonDocs({makeList({1, 3, 5}), makeList({3, 5, 7}), makeList({5, 9})}), 1u);
    EXPECT_EQ(countCommonDocs({makeList({1, 3}), makeList({})}), 0u);
}
