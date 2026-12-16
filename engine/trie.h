// trie.h - a prefix tree, used for autocomplete and spelling correction.
//
// Owner: Member 3 - Muhammad Asad
//
// A trie stores words letter by letter.  Words that share a beginning share
// the same path from the root:
//
//         (root)
//           |
//           s
//           |
//           o
//          / \        (o has two children: r and l)
//         r   l
//         |   |
//         t*  v*  ...       (* = a word ends here)
//
// Autocomplete
//     Walk down the letters of the prefix (O(length of prefix)), then read the
//     best completions.  To make that instant, EVERY node stores its own
//     "top K" list - the K highest-weighted words below it.  So answering
//     is O(prefix length), no matter how many words the trie holds.
//
//     The top-K lists are filled once, bottom-up, after all words are
//     inserted (finalize).  A word added later (e.g. a new query in the
//     query log) updates the top-K lists along its path only (update).
//
// Spelling correction
//     Find dictionary words within a small edit distance (Levenshtein: number
//     of inserted, deleted or changed letters) of a misspelled word.  We walk
//     the trie and compute one row of the edit-distance table per node; a
//     whole branch is skipped as soon as every value in its row is too big.
//     Shared prefixes share the work, which is much faster than comparing the
//     word with every dictionary word.
//
// Memory trick: all nodes live in ONE vector, and a node points to its
// children by their NUMBER in that vector (not by a C++ pointer).
#pragma once
#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

// One completion: (weight, word number).  The word itself is in Trie::words.
typedef std::pair<long long, int> Scored;

struct TrieNode {
    std::map<char, int> children;   // letter -> number of the child node
    long long weight = 0;           // > 0 means a word ends at this node
    int word = -1;                  // which word ends here (number in Trie::words)
    std::vector<Scored> top;        // best (weight, word) pairs below this node, best first
};

// One spelling candidate.
struct SimilarWord {
    int distance;
    long long weight;
    std::string word;
};

class Trie {
public:
    std::vector<TrieNode> nodes;      // nodes[0] is the root
    std::vector<std::string> words;   // every word that was inserted
    size_t k;                         // length of every top list
    size_t size = 0;                  // number of words

    explicit Trie(size_t k = 5) : k(k) { nodes.push_back(TrieNode()); }

    // ---- building ------------------------------------------------------------
    // Add a word (or replace its weight).  Call finalize() after a bulk insert.
    // Returns the number of the node where the word ends.
    int insert(const std::string& word, long long weight) {
        int node = 0;
        for (char letter : word) {
            auto child = nodes[node].children.find(letter);
            if (child == nodes[node].children.end()) {
                nodes.push_back(TrieNode());            // a new node at the end of the vector
                int new_node = (int)nodes.size() - 1;
                nodes[node].children[letter] = new_node;
                node = new_node;
            } else {
                node = child->second;
            }
        }
        if (nodes[node].weight == 0) {
            size++;
            if (nodes[node].word == -1) {
                words.push_back(word);
                nodes[node].word = (int)words.size() - 1;
            }
        }
        nodes[node].weight = weight;
        return node;
    }

    // Fill every node's top-K list, bottom-up (children before parents).
    // A child is always created AFTER its parent, so it has a bigger number:
    // walking the vector from the end to the start visits children first.
    void finalize() {
        for (int n = (int)nodes.size() - 1; n >= 0; n--) {
            std::vector<Scored> candidates;
            if (nodes[n].weight > 0) candidates.push_back({nodes[n].weight, nodes[n].word});
            for (const auto& child : nodes[n].children)
                for (const Scored& s : nodes[child.second].top) candidates.push_back(s);
            sort_best_first(candidates);
            if (candidates.size() > k) candidates.resize(k);
            nodes[n].top = candidates;
        }
    }

    // Insert/raise one word and repair the top-K lists on its path only.
    void update(const std::string& word, long long weight) {
        int end = insert(word, weight);
        int word_number = nodes[end].word;
        int node = 0;
        std::vector<int> path = {0};
        for (char letter : word) {
            node = nodes[node].children[letter];
            path.push_back(node);
        }
        for (int n : path) {
            std::vector<Scored> others;
            for (const Scored& s : nodes[n].top)
                if (s.second != word_number) others.push_back(s);   // remove the old entry
            others.push_back({weight, word_number});
            sort_best_first(others);
            if (others.size() > k) others.resize(k);
            nodes[n].top = others;
        }
    }

    // ---- autocomplete ----------------------------------------------------------
    // Number of the node reached by the letters of prefix, or -1.
    int find_node(const std::string& prefix) const {
        int node = 0;
        for (char letter : prefix) {
            auto child = nodes[node].children.find(letter);
            if (child == nodes[node].children.end()) return -1;
            node = child->second;
        }
        return node;
    }

    // The best K words that start with prefix: (weight, word) pairs.
    std::vector<std::pair<long long, std::string>> complete(const std::string& prefix) const {
        std::vector<std::pair<long long, std::string>> result;
        int node = find_node(prefix);
        if (node == -1) return result;
        for (const Scored& s : nodes[node].top) result.push_back({s.first, words[s.second]});
        return result;
    }

    bool contains(const std::string& word) const {
        int node = find_node(word);
        return node != -1 && nodes[node].weight > 0;
    }

    // ---- spelling correction ----------------------------------------------------
    // All words within max_distance edits of word.
    std::vector<SimilarWord> similar_words(const std::string& word, int max_distance) const {
        std::vector<SimilarWord> results;
        std::vector<int> first_row(word.size() + 1);
        for (size_t j = 0; j <= word.size(); j++) first_row[j] = (int)j;   // 0 1 2 3 ...
        std::string prefix;
        for (const auto& child : nodes[0].children)
            search(child.second, child.first, prefix + child.first, word, first_row, max_distance, results);
        return results;
    }

private:
    // Highest weight first; equal weights in alphabetical order.
    void sort_best_first(std::vector<Scored>& list) const {
        std::sort(list.begin(), list.end(), [this](const Scored& a, const Scored& b) {
            if (a.first != b.first) return a.first > b.first;
            return words[a.second] < words[b.second];
        });
    }

    // Standard edit-distance table, one row per node:
    // current_row[j] = distance between `prefix` (the path to this node) and
    // the first j letters of `word`.
    void search(int node, char letter, const std::string& prefix, const std::string& word,
                const std::vector<int>& previous_row, int max_distance, std::vector<SimilarWord>& results) const {
        size_t columns = word.size() + 1;
        std::vector<int> current_row(columns);
        current_row[0] = previous_row[0] + 1;
        for (size_t j = 1; j < columns; j++) {
            int insert_cost = current_row[j - 1] + 1;
            int delete_cost = previous_row[j] + 1;
            int replace_cost = previous_row[j - 1] + (word[j - 1] != letter ? 1 : 0);
            current_row[j] = std::min({insert_cost, delete_cost, replace_cost});
        }

        if (current_row.back() <= max_distance && nodes[node].weight > 0)
            results.push_back({current_row.back(), nodes[node].weight, prefix});

        int best_in_row = *std::min_element(current_row.begin(), current_row.end());
        if (best_in_row <= max_distance)          // otherwise: prune this whole branch
            for (const auto& child : nodes[node].children)
                search(child.second, child.first, prefix + child.first, word, current_row, max_distance, results);
    }
};
