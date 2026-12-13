// semantic.hpp - finds words with a similar meaning using GloVe vectors.
//
// Owner : Uswa Fatima (575207)
// Input : a GloVe text file ("word v1 v2 ... v100" per line) and the lexicon.
// How   : every vector is scaled to length 1, so cosine similarity is just a dot
//         product. For a query word we compare it with every word that is BOTH in
//         GloVe and in our lexicon and keep the k best above a threshold.
// Complexity: O(V x d) per query word (V candidates, d = 100).
// Memory: 400k words x 100 floats = about 160 MB plus the words.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "lexicon.hpp"

struct Similar {
    std::string word;
    float similarity;
};

class SemanticIndex {
public:
    // throws std::runtime_error if the file cannot be opened
    void load(const std::string& glovePath, const Lexicon& lexicon);

    std::vector<Similar> similar(const std::string& word, std::size_t k = 3,
                                 float minSimilarity = 0.6f) const;

    static bool isStopWord(const std::string& word);
    bool loaded() const { return !words_.empty(); }

private:
    std::size_t dim_ = 0;
    std::vector<float> vectors_;           // row i starts at i * dim_
    std::vector<std::string> words_;       // row -> word
    std::unordered_map<std::string, std::uint32_t> rows_;
    std::vector<std::uint32_t> candidates_;  // rows whose word is in the lexicon
};
