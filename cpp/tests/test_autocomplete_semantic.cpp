// Tests for Trie and SemanticIndex. Owner: Uswa Fatima (575207)
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>

#include "semantic.hpp"
#include "trie.hpp"

namespace {
Lexicon makeLexicon() {
    Lexicon lex;
    const char* words[] = {"tree", "trie", "trip", "train", "trace", "trade", "car", "automobile", "2024"};
    std::uint32_t df = 100;
    for (const char* w : words) lex.info(lex.addWord(w)).docFreq = df--;
    return lex;
}
}  // namespace

TEST(Trie, ReturnsFiveMostCommonInOrder) {
    Lexicon lex = makeLexicon();
    std::vector<std::string> want = {"tree", "trie", "trip", "train", "trace"};
    EXPECT_EQ(Trie(lex).complete("tr"), want);
}

TEST(Trie, CompletesOnlyTheLastWord) {
    Lexicon lex = makeLexicon();
    std::vector<std::string> want = {"binary tree"};
    EXPECT_EQ(Trie(lex).suggest("Binary TREE"), want);
    EXPECT_TRUE(Trie(lex).suggest("tree ").empty());
    EXPECT_TRUE(Trie(lex).suggest("zz").empty());
    EXPECT_TRUE(Trie(lex).suggest("20").empty());  // numbers are not suggested
}

TEST(Semantic, FindsClosestLexiconWord) {
    const char* path = "test_vectors.txt";
    std::ofstream(path) << "vehicle 1 0\ncar 0.9 0.1\nautomobile 0.8 0.3\ntree 0 1\nlorry 1 0\n";
    SemanticIndex index;
    index.load(path, makeLexicon());
    auto found = index.similar("vehicle");  // not in the lexicon, still expandable
    ASSERT_EQ(found.size(), 2u);            // lorry is not in the lexicon, tree is too far
    EXPECT_EQ(found[0].word, "car");
    EXPECT_EQ(found[1].word, "automobile");
    EXPECT_TRUE(index.similar("unknown").empty());
    std::remove(path);
}
