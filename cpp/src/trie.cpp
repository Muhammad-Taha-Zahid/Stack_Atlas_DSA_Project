// trie.cpp - see trie.hpp. Owner: Uswa Fatima (575207)
#include "trie.hpp"

#include <algorithm>

#include "tokenizer.hpp"

Trie::Trie(const Lexicon& lexicon) : lexicon_(lexicon) {
    nodes_.emplace_back();  // root

    std::vector<std::uint32_t> ids;
    for (std::uint32_t id = 0; id < lexicon.size(); ++id) {
        // pure numbers are not useful suggestions
        if (lexicon.word(id).find_first_not_of("0123456789") != std::string::npos) ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end(), [&](std::uint32_t a, std::uint32_t b) {
        std::uint32_t da = lexicon.info(a).docFreq, db = lexicon.info(b).docFreq;
        return da != db ? da > db : lexicon.word(a) < lexicon.word(b);
    });
    for (std::uint32_t id : ids) insert(id);
}

std::int32_t Trie::child(std::int32_t node, char letter) const {
    for (std::int32_t c = nodes_[node].firstChild; c != -1; c = nodes_[c].nextSibling) {
        if (nodes_[c].letter == letter) return c;
    }
    return -1;
}

void Trie::insert(std::uint32_t wordID) {
    std::int32_t node = 0;
    for (char letter : lexicon_.word(wordID)) {
        std::int32_t next = child(node, letter);
        if (next == -1) {
            next = static_cast<std::int32_t>(nodes_.size());
            Node created;
            created.letter = letter;
            created.nextSibling = nodes_[node].firstChild;  // push on the child list
            nodes_.push_back(created);
            nodes_[node].firstChild = next;
        }
        node = next;
        Node& n = nodes_[node];
        if (n.count < kTop) n.top[n.count++] = wordID;
    }
}

std::vector<std::string> Trie::complete(const std::string& prefix) const {
    std::vector<std::string> out;
    if (prefix.empty()) return out;
    std::int32_t node = 0;
    for (char letter : prefix) {
        node = child(node, letter);
        if (node == -1) return out;
    }
    for (int i = 0; i < nodes_[node].count; ++i) out.push_back(lexicon_.word(nodes_[node].top[i]));
    return out;
}

std::vector<std::string> Trie::suggest(const std::string& text) const {
    std::vector<std::string> words = tokenize(text);
    // nothing to complete if the user has just typed a space or punctuation
    if (words.empty() || tokenize(std::string(1, text.back())).empty()) return {};

    std::string before;
    for (std::size_t i = 0; i + 1 < words.size(); ++i) before += words[i] + " ";

    std::vector<std::string> out = complete(words.back());
    for (std::string& s : out) s = before + s;
    return out;
}
