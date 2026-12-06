#pragma once

#include <string>

#include "inverted_index.hpp"
#include "lexicon.hpp"

// finds the posting list of one word using the lexicon location (barrelID, offset, length)
PostingList findPostings(const Lexicon& lexicon, const std::string& outDir,
                         const std::string& word);

// prints the docIDs of a word with the field and position of every hit
void printPostings(const Lexicon& lexicon, const std::string& outDir,
                   const std::string& word);