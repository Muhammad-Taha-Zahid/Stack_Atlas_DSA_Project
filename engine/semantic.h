// semantic.h - finds words with a SIMILAR MEANING, using GloVe word vectors.
//
// Owner: Member 3 - Muhammad Asad
//
// GloVe (Stanford) gives every English word a list of 100 numbers - a
// vector - learned from billions of words of text.  Words used in similar
// contexts get vectors pointing in similar directions:
//
//     similarity(a, b) = cosine of the angle between the vectors
//                      = (a . b) / (|a| x |b|)          1 = same direction
//
// We store every vector already divided by its length (normalised), so
// cosine similarity is just a dot product.  For one query word we compute
// its dot product with ALL our vectors (a few milliseconds), and keep the
// best few with a partial sort.
//
// Semantic search then works like this (search.h):
//     query "fast sorting"
//       -> fast:    fast, quick (0.79), faster (0.77), speed (0.70) ...
//       -> sorting: sorting, sort (0.73), sorted (0.68) ...
//     A document must match each GROUP (any of its words); expanded words
//     count less than the original word (weight = SEMANTIC_WEIGHT x similarity).
//
// The vectors are trimmed to the words of our lexicon by the prepare-glove
// command, so the file is a few MB instead of 330 MB.
// No transformer models or LLMs are used - the matching logic is ours.
//
// File format: glove_vectors.npy is a NumPy ".npy" file (a short text header
// followed by all the float numbers, row after row), glove_vocab.txt has the
// word of every row, one per line.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../config.h"
#include "binary_io.h"
#include "lexicon.h"

// ---- reading and writing .npy files (only the kind we use: float32, 2-D) ----
// Returns false if the file is missing or not in the expected format.
inline bool load_npy(const std::string& path, std::vector<float>& values, size_t& rows, size_t& columns) {
    std::string data = read_whole_file(path);
    if (data.size() < 10 || data.compare(0, 6, "\x93NUMPY") != 0) return false;
    int major_version = (unsigned char)data[6];
    size_t header_length, header_start;
    if (major_version == 1) {
        header_length = (unsigned char)data[8] | ((unsigned char)data[9] << 8);
        header_start = 10;
    } else {
        uint32_t length;
        std::memcpy(&length, data.data() + 8, 4);
        header_length = length;
        header_start = 12;
    }
    std::string header = data.substr(header_start, header_length);   // {'descr': '<f4', 'shape': (N, 100), ...}
    if (header.find("<f4") == std::string::npos) return false;
    size_t open = header.find('(', header.find("shape"));
    size_t comma = header.find(',', open);
    size_t close = header.find(')', open);
    rows = std::stoull(header.substr(open + 1, comma - open - 1));
    columns = std::stoull(header.substr(comma + 1, close - comma - 1));
    size_t start = header_start + header_length;
    if (data.size() < start + rows * columns * 4) return false;
    values.resize(rows * columns);
    std::memcpy(values.data(), data.data() + start, rows * columns * 4);
    return true;
}

inline void save_npy(const std::string& path, const std::vector<float>& values, size_t rows, size_t columns) {
    std::string header = "{'descr': '<f4', 'fortran_order': False, 'shape': (" + std::to_string(rows) + ", " +
                         std::to_string(columns) + "), }";
    while ((10 + header.size() + 1) % 64 != 0) header += ' ';   // the format wants the header padded
    header += '\n';
    std::string data = "\x93NUMPY";
    data += (char)1;
    data += (char)0;
    data += (char)(header.size() & 0xFF);
    data += (char)(header.size() >> 8);
    data += header;
    data.append((const char*)values.data(), values.size() * 4);
    write_whole_file(path, data);
}

class SemanticExpander {
public:
    bool available = false;
    std::vector<std::string> words;               // row number -> word
    std::unordered_map<std::string, size_t> row_of;   // word -> row number
    std::vector<float> vectors;                   // all rows, one after another
    size_t dimensions = 0;

    explicit SemanticExpander(const std::string& index_dir) {
        std::string vocab_path = join_path(index_dir, GLOVE_VOCAB_FILE);
        std::string vectors_path = join_path(index_dir, GLOVE_VECTORS_FILE);
        size_t rows = 0;
        if (!file_exists(vocab_path) || !load_npy(vectors_path, vectors, rows, dimensions)) return;
        std::ifstream vocab(vocab_path, std::ios::binary);
        std::string line;
        while (std::getline(vocab, line)) words.push_back(line);
        if (words.size() != rows) { words.clear(); vectors.clear(); return; }
        for (size_t row = 0; row < words.size(); row++) row_of[words[row]] = row;
        available = true;
    }

    // Up to `count` words similar to `word`: (similar word, similarity) pairs.
    // Only words that exist in our lexicon (and are not too rare) are returned,
    // because other words could never match a document.
    std::vector<std::pair<std::string, double>> neighbours(const std::string& word, const Lexicon& lexicon,
                                                           size_t count = SEMANTIC_NEIGHBOURS) const {
        std::vector<std::pair<std::string, double>> result;
        auto found = row_of.find(word);
        if (!available || found == row_of.end()) return result;

        // Dot product of the word's vector with every vector = cosine similarity.
        const float* query = &vectors[found->second * dimensions];
        std::vector<float> similarities(words.size());
        for (size_t row = 0; row < words.size(); row++) {
            const float* other = &vectors[row * dimensions];
            float dot = 0;
            for (size_t d = 0; d < dimensions; d++) dot += query[d] * other[d];
            similarities[row] = dot;
        }

        // partial_sort puts only the best few rows in order, without sorting everything.
        size_t best = std::min(similarities.size(), count * 4 + 1);
        std::vector<size_t> rows(similarities.size());
        for (size_t row = 0; row < rows.size(); row++) rows[row] = row;
        std::partial_sort(rows.begin(), rows.begin() + best, rows.end(),
                          [&](size_t a, size_t b) { return similarities[a] > similarities[b]; });

        for (size_t i = 0; i < best; i++) {
            const std::string& other = words[rows[i]];
            double similarity = similarities[rows[i]];
            if (other == word || similarity < SEMANTIC_MIN_SIMILARITY) continue;
            int word_id = lexicon.get_id(other);
            if (word_id == -1 || lexicon.df[word_id] < SEMANTIC_MIN_DF) continue;
            result.push_back({other, std::round(similarity * 1000) / 1000});   // 3 decimals
            if (result.size() == count) break;
        }
        return result;
    }
};
