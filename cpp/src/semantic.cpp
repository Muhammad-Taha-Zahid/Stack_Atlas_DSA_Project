// semantic.cpp - see semantic.hpp. Owner: Uswa Fatima (575207)
#include "semantic.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <unordered_set>

#include "tokenizer.hpp"

void SemanticIndex::load(const std::string& glovePath, const Lexicon& lexicon) {
    std::ifstream in(glovePath);
    if (!in) throw std::runtime_error("cannot open " + glovePath);
    dim_ = 0;
    vectors_.clear();
    words_.clear();
    rows_.clear();
    candidates_.clear();

    std::string line;
    std::vector<float> row;
    while (std::getline(in, line)) {
        std::size_t space = line.find(' ');
        if (space == std::string::npos) continue;
        std::string word = line.substr(0, space);

        // skip entries our tokenizer can never produce (punctuation, accents, ...)
        std::vector<std::string> tokens = tokenize(word);
        if (tokens.size() != 1 || tokens[0] != word) continue;

        row.clear();
        const char* p = line.c_str() + space;
        char* end = nullptr;
        for (float v = std::strtof(p, &end); end != p; v = std::strtof(p, &end)) {
            row.push_back(v);
            p = end;
        }
        if (dim_ == 0 && row.size() > 1) dim_ = row.size();
        if (row.size() != dim_) continue;

        float norm = 0;
        for (float v : row) norm += v * v;
        norm = std::sqrt(norm);
        if (norm == 0) continue;

        std::uint32_t id = static_cast<std::uint32_t>(words_.size());
        for (float v : row) vectors_.push_back(v / norm);
        rows_.emplace(word, id);
        words_.push_back(word);
        if (lexicon.find(word) != Lexicon::kNotFound) candidates_.push_back(id);
    }
}

bool SemanticIndex::isStopWord(const std::string& word) {
    static const std::unordered_set<std::string> stop = {
        "a", "an", "and", "are", "as", "at", "be", "by", "can", "do", "does", "for", "from",
        "how", "i", "in", "is", "it", "my", "of", "on", "or", "that", "the", "this", "to",
        "was", "what", "when", "where", "which", "why", "will", "with", "you"};
    return stop.count(word) > 0;
}

std::vector<Similar> SemanticIndex::similar(const std::string& word, std::size_t k,
                                            float minSimilarity) const {
    std::vector<Similar> found;
    auto it = rows_.find(word);
    if (it == rows_.end() || isStopWord(word)) return found;

    const float* query = &vectors_[it->second * dim_];
    for (std::uint32_t id : candidates_) {
        if (id == it->second || isStopWord(words_[id])) continue;
        const float* other = &vectors_[id * dim_];
        float dot = 0;
        for (std::size_t d = 0; d < dim_; ++d) dot += query[d] * other[d];
        if (dot >= minSimilarity) found.push_back({words_[id], dot});
    }

    std::size_t keep = std::min(k, found.size());
    std::partial_sort(found.begin(), found.begin() + keep, found.end(),
                      [](const Similar& a, const Similar& b) { return a.similarity > b.similarity; });
    found.resize(keep);
    return found;
}
