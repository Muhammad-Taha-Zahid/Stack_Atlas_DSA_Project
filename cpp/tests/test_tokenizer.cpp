// test_tokenizer.cpp - tokenizer and docs.tsv unescaping.
// Owner: Muhammad Asadullah (576339), tests code by Uswa Fatima
#include <gtest/gtest.h>

#include "doc_reader.hpp"
#include "tokenizer.hpp"

using Tokens = std::vector<std::string>;

TEST(Tokenizer, LowercasesAndSplitsOnPunctuation) {
    EXPECT_EQ(tokenize("Hello, World!"), (Tokens{"hello", "world"}));
}

TEST(Tokenizer, KeepsDigitsAndStopWords) {
    EXPECT_EQ(tokenize("data structures and algorithms 101"),
            (Tokens{"data", "structures", "and", "algorithms", "101"}));
}

TEST(Tokenizer, CodeAndSymbols) {
    EXPECT_EQ(tokenize("C++ & O(n log n); a[i]>=b"), (Tokens{"c", "o", "n", "log", "n", "a", "i", "b"}));
}

TEST(Tokenizer, NonAsciiBytesAreSeparators) {
    EXPECT_EQ(tokenize("caf\xC3\xA9 175\xC2\xB0" "C"), (Tokens{"caf", "175", "c"}));
}

TEST(Tokenizer, EmptyAndOnlySeparators) {
    EXPECT_TRUE(tokenize("").empty());
    EXPECT_TRUE(tokenize(" \t\n--!!").empty());
}

TEST(DocReader, UnescapeUndoesPythonEscaping) {
    EXPECT_EQ(unescapeField("a\\tb\\nc\\rd\\\\e"), "a\tb\nc\rd\\e");
    EXPECT_EQ(unescapeField("no escapes"), "no escapes");
    EXPECT_EQ(unescapeField("trailing\\"), "trailing\\");
}
