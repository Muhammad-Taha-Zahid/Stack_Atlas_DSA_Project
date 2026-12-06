#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../src/barrels.hpp"
#include "../src/build_inverted.hpp"
#include "../src/doc_store.hpp"
#include "../src/forward_index.hpp"
#include "../src/hits.hpp"
#include "../src/lexicon.hpp"
#include "../src/search.hpp"

namespace {
const std::string kTestDir = "test_out/search_engine";

void writeSampleTsv(const std::string& path) {
    std::ofstream out(path);
    // docID \t title \t tags \t question \t answer \t code
    out << "10\tBinary search tree traversal\tcpp trees algorithms\t"
           "How do I traverse a binary search tree in order?\t"
           "Use recursion on left child then root then right child.\t"
           "void inorder(Node* root) {}\n";
    out << "20\tHash table collision handling\tcpp hash-map\t"
           "What is chaining in hash tables?\t"
           "A binary tree or linked list can store bucket collisions.\t"
           "std::vector<std::list<int>> buckets;\n";
    out << "30\tQuick sort vs merge sort\talgorithms sorting\t"
           "Which sorting algorithm is faster in practice?\t"
           "Quicksort has better cache locality than merge sort.\t"
           "std::sort(v.begin(), v.end());\n";
}
}  // namespace

TEST(SearchEngineTest, DocStoreDirectSeekAndSnippet) {
    std::filesystem::remove_all(kTestDir);
    std::filesystem::create_directories(kTestDir);

    std::string tsvPath = kTestDir + "/docs.tsv";
    writeSampleTsv(tsvPath);

    std::uint32_t count = buildDocStore(tsvPath, kTestDir);
    EXPECT_EQ(count, 3u);

    DocStore store(kTestDir);
    ASSERT_TRUE(store.isOpen());
    EXPECT_EQ(store.size(), 3u);

    auto doc20 = store.get(20);
    ASSERT_TRUE(doc20.has_value());
    EXPECT_EQ(doc20->docID, 20u);
    EXPECT_EQ(doc20->title, "Hash table collision handling");
    EXPECT_EQ(doc20->tags, "cpp hash-map");
    EXPECT_EQ(doc20->snippet, "What is chaining in hash tables?");

    EXPECT_FALSE(store.get(999).has_value());
}

TEST(SearchEngineTest, FieldWeightsPrioritizeTitleAndTagOverBodyAndCode) {
    std::filesystem::remove_all(kTestDir);
    std::filesystem::create_directories(kTestDir);

    Lexicon lexicon;
    lexicon.addWord("dijkstra");
    lexicon.info(0).docFreq = 5;

    // 5 docs each hit "dijkstra" once at position 0 in a different field
    QueryLists ql;
    ql.words = {"dijkstra"};
    ql.tier = Tier::Full;
    ql.commonDocs = 5;
    ql.lists = {{
        {1, {packHit(Field::Code, 0)}},
        {2, {packHit(Field::Answer, 0)}},
        {3, {packHit(Field::Question, 0)}},
        {4, {packHit(Field::Tag, 0)}},
        {5, {packHit(Field::Title, 0)}},
    }};

    SearchEngine engine(lexicon, kTestDir);
    SearchResponse res = engine.rank(ql, LoadStats{}, 5);

    ASSERT_EQ(res.results.size(), 5u);
    EXPECT_EQ(res.results[0].docID, 5u);  // Title
    EXPECT_EQ(res.results[1].docID, 4u);  // Tag
    EXPECT_EQ(res.results[2].docID, 3u);  // Question
    EXPECT_EQ(res.results[3].docID, 2u);  // Answer
    EXPECT_EQ(res.results[4].docID, 1u);  // Code
}

TEST(SearchEngineTest, SameFieldProximityBoostsAdjacentTerms) {
    std::filesystem::remove_all(kTestDir);
    std::filesystem::create_directories(kTestDir);

    Lexicon lexicon;
    lexicon.addWord("binary");
    lexicon.addWord("tree");
    lexicon.info(0).docFreq = 3;
    lexicon.info(1).docFreq = 3;

    // doc 1: "binary" at Answer:0, "tree" at Answer:20 (far apart)
    // doc 2: "binary" at Answer:4, "tree" at Answer:5  (adjacent in same field)
    // doc 3: "binary" at Title:0,  "tree" at Answer:0  (different fields - no proximity bonus)
    QueryLists ql;
    ql.words = {"binary", "tree"};
    ql.tier = Tier::Full;
    ql.commonDocs = 3;
    ql.lists = {
        {
            {1, {packHit(Field::Answer, 0)}},
            {2, {packHit(Field::Answer, 4)}},
            {3, {packHit(Field::Question, 0)}},
        },
        {
            {1, {packHit(Field::Answer, 20)}},
            {2, {packHit(Field::Answer, 5)}},
            {3, {packHit(Field::Answer, 0)}},
        }
    };

    SearchEngine engine(lexicon, kTestDir);
    SearchResponse res = engine.rank(ql, LoadStats{}, 3);

    ASSERT_EQ(res.results.size(), 3u);
    EXPECT_EQ(res.results[0].docID, 2u);  // adjacent in Answer wins
}

TEST(SearchEngineTest, EndToEndBuildAndSearchWithMetadata) {
    std::filesystem::remove_all(kTestDir);
    std::filesystem::create_directories(kTestDir);

    std::string tsvPath = kTestDir + "/docs.tsv";
    writeSampleTsv(tsvPath);

    Lexicon lexicon = buildLexicon(tsvPath);
    buildForwardIndex(tsvPath, lexicon, kTestDir);
    buildDocStore(tsvPath, kTestDir);

    ForwardIndex forward(kTestDir, lexicon.size());
    BarrelMap barrelMap = BarrelMap::balanced(lexicon, 4);
    buildInvertedIndex(forward, lexicon, barrelMap, kTestDir);
    barrelMap.save(kTestDir + "/barrels.txt");
    lexicon.save(kTestDir + "/lexicon.txt");

    SearchEngine engine(lexicon, kTestDir);

    // "binary tree" appears in Title/Question of doc 10 and only Answer of doc 20
    SearchResponse res = engine.search("binary tree", 5, false);
    ASSERT_GE(res.results.size(), 2u);
    EXPECT_EQ(res.results[0].docID, 10u);
    EXPECT_EQ(res.results[0].title, "Binary search tree traversal");
    EXPECT_EQ(res.results[0].tags, "cpp trees algorithms");
    EXPECT_EQ(res.results[0].matchedTerms, 2u);
    EXPECT_EQ(res.results[1].docID, 20u);

    // Strict AND mode filters out partial matches
    SearchResponse strictRes = engine.search("binary traversal", 5, true);
    ASSERT_EQ(strictRes.results.size(), 1u);
    EXPECT_EQ(strictRes.results[0].docID, 10u);
}
