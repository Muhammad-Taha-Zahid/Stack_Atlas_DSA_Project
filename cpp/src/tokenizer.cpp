// tokenizer.cpp - see tokenizer.hpp. Owner: Uswa Fatima (575207)
#include "tokenizer.hpp"

namespace {
// We test ASCII ranges by hand instead of std::isalnum, because isalnum depends
// on the locale and is undefined for negative chars (UTF-8 bytes >= 0x80).
bool isAsciiAlnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

char toLowerAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}
}  // namespace

std::vector<std::string> tokenize(const std::string& text) {
    std::vector<std::string> tokens;
    std::string current;
    for (char c : text) {
        if (isAsciiAlnum(c)) {
            current += toLowerAscii(c);
        } else if (!current.empty()) {        // separator ends the current token
            tokens.push_back(current);
            current.clear();
        }
    }
    if (!current.empty()) tokens.push_back(current);   // token at the very end
    return tokens;
}
