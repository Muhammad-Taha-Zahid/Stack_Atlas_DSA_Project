#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "../src/barrels.hpp"
#include "../src/build_inverted.hpp"
#include "../src/delta_barrel.hpp"
#include "../src/doc_store.hpp"
#include "../src/forward_index.hpp"
#include "../src/hits.hpp"
#include "../src/lexicon.hpp"
#include "../src/search.hpp"

namespace {
const std::string kTestDir = "test_out/search_engine";

// Matches DocReader's 12-column TSV layout:
// col 0: docID, col 1: site, col 2: score, col 3: viewCount, col 4: answerCount,
// col 5: hasAccepted, col 6: creationDate, cols 7..11: Title, Tag, Question, Answer, Code
void writeSampleTsv(const std::string& path) {
    std::ofstream out(path);
    out << "docID\tsite\tscore\tviewCount\tanswerCount\thasAccepted\tcreationDate\ttitle\ttags\tquestion\tanswer\tcode\n";
    out << "10\tcs\t42\t15000\t3\t1\t2024-06-15T12:00:00.000\t"
           "Binary search tree traversal\tcpp trees algorithms\t"
           "How do I traverse a binary search tree in order?\t"
           "Use recursion on left child then root then right child.\t"
           "void inorder(Node* root) {}\n";
    out << "20\tcs\t5\t300\t1\t0\t2018-02-10T08:30:00.000\t"
           "Hash table collision handling\tcpp hash-map\t"
           "What is chaining in hash tables?\t"
           "A binary tree or linked list can store bucket collisions.\t"
           "std::vector<std::list<int>> buckets;\n";
    out << "30\tcs\t18\t4200\t2\t1\t2022-11-01T14:20:00.000\t"
           "Quick sort vs merge sort\talgorithms sorting\t"
           "Which sorting algorithm is faster in practice?\t"
           "Quicksort has better cache locality than merge sort.\t"
           "std::sort(v.begin(), v.end());\n";
}
}  // namespace

TEST(SearchEngineTest, DocStoreDirectSeekAndFullMetadata) {
    std::filesystem::remove_all(kTestDir);
    std::filesystem::create_directories(kTestDir);

    std::string tsvPath = kTestDir + "/docs.tsv";
    writeSampleTsv(tsvPath);

    std::uint32_t count = buildDocStore(tsvPath, kTestDir);
    EXPECT_EQ(count, 3u);

    DocStore store(kTestDir);
    ASSERT_TRUE(store.isOpen());
    EXPECT_EQ(store.size(), 3u);

    auto doc10 = store.get(10);
    ASSERT_TRUE(doc10.has_value());
    EXPECT_EQ(doc10->docID, 10u);
    EXPECT_EQ(doc10->site, "cs");
    EXPECT_EQ(doc10->score, 42);
    EXPECT_EQ(doc10->viewCount, 15000);
    EXPECT_EQ(doc10->answerCount, 3);
    EXPECT_TRUE(doc10->hasAccepted);
    EXPECT_EQ(doc10->creationYear, 2024u);
    EXPECT_EQ(doc10->title, "Binary search tree traversal");
    EXPECT_EQ(doc10->tags, "cpp trees algorithms");
    EXPECT_EQ(doc10->snippet, "What is chaining in hash tables?" == doc10->snippet ? "" : "How do I traverse a binary search tree in order?");

    auto doc20 = store.get(20);
    ASSERT_TRUE(doc20.has_value());
    EXPECT_EQ(doc20->score, 5);
    EXPECT_EQ(doc20->viewCount, 300);
    EXPECT_FALSE(doc20->hasAccepted);
    EXPECT_EQ(doc20->creationYear, 2018u);

    EXPECT_FALSE(store.get(999).has_value());
}

TEST(SearchEngineTest, MetadataSignalsScoreViewsAcceptedAndDateAffectRanking) {
    std::filesystem::remove_all(kTestDir);
    std::filesystem::create_directories(kTestDir);

    std::string tsvPath = kTestDir + "/meta_rank.tsv";
    std::ofstream out(tsvPath);
    out << "docID\tsite\tscore\tviewCount\tanswerCount\thasAccepted\tcreationDate\ttitle\ttags\tquestion\tanswer\tcode\n";
    // Identical text across all 5 docs, varying only one metadata signal at a time:
    out << "1\tcs\t0\t10\t1\t0\t2012-01-01T00:00:00.000\tTrie prefix lookup\tcpp\tHow to implement a trie?\tUse nodes.\t\n";
    out << "2\tcs\t0\t10\t1\t0\t2026-01-01T00:00:00.000\tTrie prefix lookup\tcpp\tHow to implement a trie?\tUse nodes.\t\n";  // newer date
    out << "3\tcs\t0\t10\t1\t1\t2026-01-01T00:00:00.000\tTrie prefix lookup\tcpp\tHow to implement a trie?\tUse nodes.\t\n";  // + accepted
    out << "4\tcs\t0\t100000\t1\t1\t2026-01-01T00:00:00.000\tTrie prefix lookup\tcpp\tHow to implement a trie?\tUse nodes.\t\n";  // + views
    out << "5\tcs\t250\t100000\t1\t1\t2026-01-01T00:00:00.000\tTrie prefix lookup\tcpp\tHow to implement a trie?\tUse nodes.\t\n";  // + score
    out.close();

    Lexicon lexicon = buildLexicon(tsvPath);
    buildForwardIndex(tsvPath, lexicon, kTestDir);
    buildDocStore(tsvPath, kTestDir);
    ForwardIndex forward(kTestDir, lexicon.size());
    BarrelMap barrelMap = BarrelMap::balanced(lexicon, 4);
    buildInvertedIndex(forward, lexicon, barrelMap, kTestDir);
    barrelMap.save(kTestDir + "/barrels.txt");
    lexicon.save(kTestDir + "/lexicon.txt");

    SearchEngine engine(lexicon, kTestDir);
    SearchResponse res = engine.search("trie prefix", 5, true);

    ASSERT_EQ(res.results.size(), 5u);
    EXPECT_EQ(res.results[0].docID, 5u);  // score + views + accepted + recent
    EXPECT_EQ(res.results[1].docID, 4u);  // views + accepted + recent
    EXPECT_EQ(res.results[2].docID, 3u);  // accepted + recent
    EXPECT_EQ(res.results[3].docID, 2u);  // recent date beats old date
    EXPECT_EQ(res.results[4].docID, 1u);  // baseline
}

TEST(SearchEngineTest, FieldWeightsPrioritizeTitleAndTagOverBodyAndCode) {
    std::filesystem::remove_all(kTestDir);
    std::filesystem::create_directories(kTestDir);

    Lexicon lexicon;
    lexicon.addWord("dijkstra");
    lexicon.info(0).docFreq = 5;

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
    EXPECT_EQ(res.results[0].docID, 5u);
    EXPECT_EQ(res.results[1].docID, 4u);
    EXPECT_EQ(res.results[2].docID, 3u);
    EXPECT_EQ(res.results[3].docID, 2u);
    EXPECT_EQ(res.results[4].docID, 1u);
}

TEST(SearchEngineTest, SameFieldProximityBoostsAdjacentTerms) {
    std::filesystem::remove_all(kTestDir);
    std::filesystem::create_directories(kTestDir);

    Lexicon lexicon;
    lexicon.addWord("binary");
    lexicon.addWord("tree");
    lexicon.info(0).docFreq = 3;
    lexicon.info(1).docFreq = 3;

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
    EXPECT_EQ(res.results[0].docID, 2u);
}

TEST(SearchEngineTest, DeltaBarrelIngestsJsonTxtManualAndMergesWithoutBlockingSearch) {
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

    DeltaBarrel delta(kTestDir, 100);
    SearchEngine engine(lexicon, kTestDir, ScoreWeights{}, 10, &delta);

    // 1. Ingest JSON file
    std::string jsonPath = kTestDir + "/batch.json";
    {
        std::ofstream jout(jsonPath);
        jout << R"([
            {"title": "Red black tree balancing", "tags": "cpp trees", "question": "How do rotations restore invariants?", "score": 88, "views": 9000, "accepted": true, "date": "2025-04-10"},
            {"title": "Skip list probabilistic search", "tags": "algorithms", "question": "Skip lists vs balanced trees", "score": 30, "views": 2500, "accepted": true, "date": "2024-09-01"}
        ])";
    }
    auto jsonIDs = delta.ingestJsonFile(jsonPath);
    ASSERT_EQ(jsonIDs.size(), 2u);

    // 2. Ingest plain text file
    std::string txtPath = kTestDir + "/notes.txt";
    {
        std::ofstream tout(txtPath);
        tout << "B-tree disk page layout\n"
                "Databases store B-tree nodes aligned to 4KB disk pages for fast lookup.\n";
    }
    std::uint32_t txtID = delta.ingestTextFile(txtPath, "", "databases storage");
    EXPECT_EQ(txtID, 102u);

    // 3. Ingest manual entry
    RawDocumentInput manualDoc;
    manualDoc.title = "AVL tree height balance factor";
    manualDoc.tags = "cpp trees";
    manualDoc.question = "Difference between AVL tree and red black tree?";
    manualDoc.score = 60;
    manualDoc.viewCount = 5000;
    manualDoc.hasAccepted = true;
    manualDoc.creationDate = "2026-01-20";
    std::uint32_t manualID = delta.ingestDocument(manualDoc);
    EXPECT_EQ(manualID, 103u);

    // Immediately searchable from in-memory delta barrel BEFORE disk merge
    SearchResponse beforeMerge = engine.search("red black tree", 10, true);
    ASSERT_GE(beforeMerge.results.size(), 2u);
    EXPECT_EQ(beforeMerge.results[0].docID, 100u);

    // Concurrent search reader runs continuously while async background merge executes
    std::atomic<bool> done{false};
    std::atomic<std::size_t> searchCount{0};
    std::thread reader([&]() {
        while (!done.load()) {
            auto r = engine.search("tree", 10, false);
            EXPECT_FALSE(r.results.empty());
            searchCount.fetch_add(1);
        }
    });

    ASSERT_TRUE(delta.triggerAsyncMerge());
    delta.waitForMerge();
    done.store(true);
    reader.join();

    EXPECT_GT(searchCount.load(), 0u);
    EXPECT_EQ(delta.stats().mergesCompleted, 1u);

    // Reload disk lexicon + DocStore and verify merged documents persist on disk
    Lexicon diskLexicon;
    diskLexicon.load(kTestDir + "/lexicon.txt");
    SearchEngine diskEngine(diskLexicon, kTestDir);

    SearchResponse afterMerge = diskEngine.search("red black tree", 10, true);
    ASSERT_GE(afterMerge.results.size(), 2u);
    EXPECT_EQ(afterMerge.results[0].docID, 100u);
    EXPECT_EQ(afterMerge.results[0].postScore, 88);
    EXPECT_TRUE(afterMerge.results[0].hasAccepted);

    SearchResponse txtSearch = diskEngine.search("4kb disk pages", 5, true);
    ASSERT_EQ(txtSearch.results.size(), 1u);
    EXPECT_EQ(txtSearch.results[0].docID, txtID);
}
