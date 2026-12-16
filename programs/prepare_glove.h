// prepare_glove.h - keeps only the GloVe vectors of words in OUR lexicon.
//
// Owner: Member 3 - Muhammad Asad
//
// glove.6B.100d.txt has 400,000 words (about 330 MB).  Most of them never
// appear in our documents, so we keep only the ones that do, normalise every
// vector to length 1, and save them as a compact .npy file.
//
// Usage (after "stackatlas build"):
//     stackatlas prepare-glove data/glove.6B.100d.txt
#pragma once
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "../engine/lexicon.h"
#include "../engine/semantic.h"

inline int prepare_glove(const std::string& glove_file, const std::string& index_dir) {
    auto start = std::chrono::steady_clock::now();
    Lexicon lexicon = Lexicon::load(join_path(index_dir, LEXICON_FILE));
    std::ifstream file(glove_file, std::ios::binary);
    if (!file) {
        std::cerr << "cannot open " << glove_file << "\n";
        return 1;
    }
    std::vector<std::string> words;
    std::vector<float> vectors;
    size_t dimensions = 0;
    std::string line;
    while (std::getline(file, line)) {          // "the 0.418 0.24968 -0.41242 ..."
        std::istringstream parts(line);
        std::string word;
        parts >> word;
        if (lexicon.get_id(word) == -1) continue;
        std::vector<float> vector;
        float number;
        while (parts >> number) vector.push_back(number);
        if (dimensions == 0) dimensions = vector.size();
        if (vector.size() != dimensions) continue;
        double length = 0;                       // divide by the length -> dot product = cosine
        for (float x : vector) length += (double)x * x;
        length = std::sqrt(length) + 1e-9;
        for (float x : vector) vectors.push_back((float)(x / length));
        words.push_back(word);
    }
    save_npy(join_path(index_dir, GLOVE_VECTORS_FILE), vectors, words.size(), dimensions);
    std::ofstream vocab(join_path(index_dir, GLOVE_VOCAB_FILE), std::ios::binary);
    for (const std::string& word : words) vocab << word << '\n';
    std::cout << "Kept " << words.size() << " of the lexicon's " << lexicon.size() << " words ("
              << vectors.size() * 4 / 1e6 << " MB) in "
              << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << " s\n";
    return 0;
}
