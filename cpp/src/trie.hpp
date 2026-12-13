// trie.hpp - prefix tree over the lexicon for autocomplete.
//
// Owner : Uswa Fatima (575207)
// Idea  : every node remembers the (up to) 5 most common words below it. Words are
//         inserted from most to least common, so the first 5 words that pass through
//         a node are its best 5 and nothing has to be sorted at query time.
// Layout: nodes live in one vector. Children form a linked list (firstChild,
//         nextSibling), which is far smaller than an array of 36 pointers per node.
// Complexity: build O(total characters x alphabet), lookup O(prefix length x alphabet),
//         alphabet <= 36, so a lookup does not depend on the size of the lexicon.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "lexicon.hpp"

class Trie {
public:
    static constexpr int kTop = 5;

    explicit Trie(const Lexicon& lexicon);

    // Up to 5 words that start with prefix, most documents first.
    std::vector<std::string> complete(const std::string& prefix) const;

    // Completes only the last word of text: "binary tr" -> "binary tree", ...
    std::vector<std::string> suggest(const std::string& text) const;

private:
    struct Node {
        char letter = 0;
        std::int32_t firstChild = -1;
        std::int32_t nextSibling = -1;
        std::uint8_t count = 0;        // entries used in top
        std::uint32_t top[kTop] = {};  // wordIDs
    };

    std::int32_t child(std::int32_t node, char letter) const;  // -1 if absent
    void insert(std::uint32_t wordID);

    const Lexicon& lexicon_;
    std::vector<Node> nodes_;
};
