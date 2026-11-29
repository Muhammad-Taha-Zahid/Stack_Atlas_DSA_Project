// tokenizer.hpp - split text into lowercase alphanumeric tokens.
//
// Owner : Uswa Fatima (575207)
// Input : any UTF-8 / ASCII string
// Output: tokens made of [a-z0-9]; every other byte is a separator
//         ("C++ & O(n)" -> "c", "o", "n"). No stemming, stop words kept,
//         because the brief requires "data structures and algorithms" to match all 4 words.
// Complexity: O(L) time for a string of length L, O(L) space for the tokens.
#pragma once
#include <string>
#include <vector>

std::vector<std::string> tokenize(const std::string& text);
