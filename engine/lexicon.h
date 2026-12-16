// lexicon.h - the dictionary of every word in the collection.
//
// Owner: Member 1 - Muhammad Muthar
//
// The lexicon gives every distinct word a unique number, its WORD ID.
// After that, the rest of the engine works only with numbers, which are
// smaller and faster to compare than strings.
//
// For each word we also remember:
//     df (document frequency)   in how many documents the word appears
//     cf (collection frequency) how many times it appears in total
//
// Data structure: a hash map (std::unordered_map) from word to word ID, so
// looking a word up takes O(1) time on average, plus three vectors indexed
// by word ID (the word itself, its df and its cf).
//
// File format (lexicon.txt) - one line per word, the line number IS the word ID:
//     python<TAB>18234<TAB>90211
//     java<TAB>9921<TAB>40122
#pragma once
#include <fstream>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "binary_io.h"

class Lexicon {
public:
    std::unordered_map<std::string, int> word_to_id;   // "python" -> 0
    std::vector<std::string> words;                    // 0 -> "python"
    std::vector<long long> df;                         // 0 -> number of documents containing "python"
    std::vector<long long> cf;                         // 0 -> total number of times "python" appears

    size_t size() const { return words.size(); }

    // Word ID of `word`, or -1 if the word has never been seen.
    int get_id(const std::string& word) const {
        auto found = word_to_id.find(word);
        return found == word_to_id.end() ? -1 : found->second;
    }

    // Word ID of `word`; a new word gets the next free ID.
    int get_or_add(const std::string& word) {
        int word_id = get_id(word);
        if (word_id == -1) {
            word_id = (int)words.size();
            word_to_id[word] = word_id;
            words.push_back(word);
            df.push_back(0);
            cf.push_back(0);
        }
        return word_id;
    }

    // Update df and cf after indexing one document.
    // word_counts: word ID -> number of times it appears in this document
    void record_document(const std::map<int, long long>& word_counts) {
        for (const auto& entry : word_counts) {
            df[entry.first] += 1;
            cf[entry.first] += entry.second;
        }
    }

    // ---- files --------------------------------------------------------------
    void save(const std::string& path) const {
        write_file(path + ".tmp", words, df, cf);
        fs::rename(path + ".tmp", path);   // replace in one step, so the file is never half-written
    }

    static void write_file(const std::string& path, const std::vector<std::string>& words,
                           const std::vector<long long>& df, const std::vector<long long>& cf) {
        std::ofstream file(path, std::ios::binary);
        for (size_t i = 0; i < words.size(); i++)
            file << words[i] << '\t' << df[i] << '\t' << cf[i] << '\n';
    }

    static Lexicon load(const std::string& path) {
        Lexicon lexicon;
        std::ifstream file(path, std::ios::binary);
        std::string line;
        while (std::getline(file, line)) {
            size_t tab1 = line.find('\t');
            size_t tab2 = line.find('\t', tab1 + 1);
            if (tab1 == std::string::npos || tab2 == std::string::npos) continue;
            std::string word = line.substr(0, tab1);
            lexicon.word_to_id[word] = (int)lexicon.words.size();
            lexicon.words.push_back(word);
            lexicon.df.push_back(std::stoll(line.substr(tab1 + 1, tab2 - tab1 - 1)));
            lexicon.cf.push_back(std::stoll(line.substr(tab2 + 1)));
        }
        return lexicon;
    }
};
