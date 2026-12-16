// tokenizer.h - turns raw text into a list of words ("tokens").
//
// Owner: Member 1 - Muhammad Muthar
//
// Every piece of text (documents AND search queries) goes through the same
// function, so a word is always written the same way in the index and in
// the query.  Steps:
//
//     1. strip_html : remove HTML tags such as <p> and <code>, decode &amp; etc.
//     2. lower-case : "Python" and "python" become the same word
//     3. find words : walk through the letters and cut out the words
//
// Programming words are kept whole, because they matter on this site:
//     "c++", "c#", ".net", "node.js", "std::vector" -> "std", "vector"
//
// Stop words ("the", "and", ...) are NOT removed.  The project asks that
// a query such as "data structures and algorithms" must match "and" too.
// Common words still count for very little in ranking (see ranking.h).
#pragma once
#include <string>
#include <vector>

#include "../config.h"
#include "json.h"

// ---------------------------------------------------------------------------
// Small text helpers (also used by other files)
// ---------------------------------------------------------------------------
inline bool is_letter_or_digit(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

inline std::string to_lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
    return text;
}

inline bool starts_with(const std::string& text, const std::string& prefix) {
    return text.compare(0, prefix.size(), prefix) == 0;
}

inline bool ends_with(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// How many bytes long is the "space" that starts at text[i]?  0 = not a space.
// Besides ' ', tab and newline this knows the Unicode spaces, e.g. &nbsp;.
inline int space_length(const std::string& text, size_t i) {
    unsigned char c = text[i];
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') return 1;
    if (i + 1 < text.size() && c == 0xC2 && ((unsigned char)text[i + 1] == 0xA0 || (unsigned char)text[i + 1] == 0x85)) return 2;
    if (i + 2 < text.size() && c == 0xE2) {
        unsigned char b = text[i + 1], d = text[i + 2];
        if (b == 0x80 && ((d >= 0x80 && d <= 0x8A) || d == 0xA8 || d == 0xA9 || d == 0xAF)) return 3;
        if (b == 0x81 && d == 0x9F) return 3;
    }
    if (i + 2 < text.size() && c == 0xE3 && (unsigned char)text[i + 1] == 0x80 && (unsigned char)text[i + 2] == 0x80) return 3;
    return 0;
}

// "  a   b c " -> ["a", "b", "c"]   (split on any kind of space)
inline std::vector<std::string> split_on_spaces(const std::string& text) {
    std::vector<std::string> parts;
    std::string current;
    size_t i = 0;
    while (i < text.size()) {
        int space = space_length(text, i);
        if (space > 0) {
            if (!current.empty()) parts.push_back(current);
            current.clear();
            i += space;
        } else {
            current += text[i];
            i++;
        }
    }
    if (!current.empty()) parts.push_back(current);
    return parts;
}

// ["a", "b", "c"] + " " -> "a b c"
inline std::string join(const std::vector<std::string>& parts, const std::string& glue) {
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i > 0) out += glue;
        out += parts[i];
    }
    return out;
}

// Remove spaces at both ends: "  hi  " -> "hi"
inline std::string strip(const std::string& text) {
    size_t start = 0, end = text.size();
    while (start < end && space_length(text, start) == 1) start++;
    while (end > start && space_length(text, end - 1) == 1) end--;
    return text.substr(start, end - start);
}

// Number of characters (not bytes) in UTF-8 text: "é" is 2 bytes but 1 character.
inline size_t utf8_length(const std::string& text) {
    size_t count = 0;
    for (unsigned char c : text)
        if ((c & 0xC0) != 0x80) count++;    // count only the FIRST byte of every character
    return count;
}

// The first `count` characters of UTF-8 text (never cuts a character in half).
inline std::string utf8_prefix(const std::string& text, size_t count) {
    size_t seen = 0;
    for (size_t i = 0; i < text.size(); i++) {
        if (((unsigned char)text[i] & 0xC0) != 0x80) {
            if (seen == count) return text.substr(0, i);
            seen++;
        }
    }
    return text;
}

// ---------------------------------------------------------------------------
// HTML
// ---------------------------------------------------------------------------
// "&amp;" -> "&", "&#39;" -> "'", "&eacute;" -> "é" ...
inline std::string decode_entities(const std::string& text) {
    struct Entity { const char* name; unsigned code; };
    static const Entity NAMED[] = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''},
        {"nbsp", 0xA0}, {"copy", 0xA9}, {"reg", 0xAE}, {"trade", 0x2122}, {"hellip", 0x2026},
        {"mdash", 0x2014}, {"ndash", 0x2013}, {"lsquo", 0x2018}, {"rsquo", 0x2019},
        {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"laquo", 0xAB}, {"raquo", 0xBB},
        {"times", 0xD7}, {"divide", 0xF7}, {"deg", 0xB0}, {"plusmn", 0xB1}, {"middot", 0xB7},
        {"bull", 0x2022}, {"euro", 0x20AC}, {"pound", 0xA3}, {"yen", 0xA5}, {"cent", 0xA2},
        {"sect", 0xA7}, {"para", 0xB6}, {"larr", 0x2190}, {"rarr", 0x2192}, {"uarr", 0x2191},
        {"darr", 0x2193}, {"harr", 0x2194}, {"rArr", 0x21D2}, {"lArr", 0x21D0}, {"ne", 0x2260},
        {"le", 0x2264}, {"ge", 0x2265}, {"infin", 0x221E}, {"eacute", 0xE9}, {"egrave", 0xE8},
        {"aacute", 0xE1}, {"agrave", 0xE0}, {"ouml", 0xF6}, {"uuml", 0xFC}, {"auml", 0xE4},
        {"szlig", 0xDF}, {"ccedil", 0xE7}, {"ntilde", 0xF1}, {"iexcl", 0xA1}, {"iquest", 0xBF},
        {"shy", 0xAD}, {"zwnj", 0x200C}, {"zwj", 0x200D}, {"thinsp", 0x2009}, {"ensp", 0x2002},
        {"emsp", 0x2003}, {"sup2", 0xB2}, {"sup3", 0xB3}, {"frac12", 0xBD}, {"micro", 0xB5},
    };
    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        size_t semicolon = (text[i] == '&') ? text.find(';', i) : std::string::npos;
        if (semicolon == std::string::npos || semicolon - i > 10) {   // not an entity
            out += text[i++];
            continue;
        }
        std::string name = text.substr(i + 1, semicolon - i - 1);
        long code = -1;
        if (name.size() > 1 && name[0] == '#') {                       // &#39;  or  &#x27;
            try {
                if (name[1] == 'x' || name[1] == 'X') code = std::stol(name.substr(2), nullptr, 16);
                else code = std::stol(name.substr(1));
            } catch (...) { code = -1; }
        } else {
            for (const Entity& entity : NAMED)
                if (name == entity.name) code = entity.code;
        }
        if (code < 0 || code > 0x10FFFF) { out += text[i++]; continue; }
        Json::append_utf8(out, (unsigned)code);
        i = semicolon + 1;
    }
    return out;
}

// Remove HTML tags, decode HTML entities and tidy the spaces.
//     "<p>a &amp;   b</p>"  ->  "a & b"
inline std::string strip_html(const std::string& text) {
    // Links: <a href="https://x.org">name</a> becomes  "name (https://x.org)"  so the web page can
    // turn the address into a clickable link.  The address is added only when the visible
    // text does not already show it.
    std::string without_tags;
    std::string href;                 // address of the <a> tag we are inside ("" = none)
    size_t link_text_start = 0;       // where the visible text of that link starts
    size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '<') {
            size_t close = text.find('>', i + 1);
            if (close != std::string::npos && close > i + 1) {   // <anything> is a tag
                std::string tag = text.substr(i + 1, close - i - 1);
                std::string lower_tag = to_lower(tag);
                if (lower_tag.size() > 2 && lower_tag[0] == 'a' && (lower_tag[1] == ' ' || lower_tag[1] == '\n')) {
                    size_t h = lower_tag.find("href=");
                    href.clear();
                    if (h != std::string::npos && h + 5 < tag.size()) {
                        char quote = tag[h + 5];
                        size_t from = h + 6, to;
                        if (quote == '"' || quote == '\'') to = tag.find(quote, from);
                        else { from = h + 5; to = tag.find(' ', from); }
                        if (to == std::string::npos) to = tag.size();
                        std::string url = tag.substr(from, to - from);
                        if (url.compare(0, 7, "http://") == 0 || url.compare(0, 8, "https://") == 0) href = url;
                    }
                    link_text_start = without_tags.size();
                } else if (lower_tag == "/a") {
                    if (!href.empty() && without_tags.find(href, link_text_start) == std::string::npos &&
                        without_tags.find(decode_entities(href), link_text_start) == std::string::npos)
                        without_tags += " (" + href + ")";
                    href.clear();
                }
                without_tags += ' ';
                i = close + 1;
                continue;
            }
        }
        without_tags += text[i++];
    }
    return join(split_on_spaces(decode_entities(without_tags)), " ");
}

// ---------------------------------------------------------------------------
// Words
// ---------------------------------------------------------------------------
// Split text into lower-case words.
//
//   tokenize("How do I use C++ templates with Node.js?")
//     -> how, do, i, use, c++, templates, with, node.js
//
// What counts as a word:
//     ".net"                         the word .net
//     letters/digits                 e.g. "python", "404"
//     ... joined by . or _           e.g. "node.js", "my_var"
//     ... ending in + or #           e.g. "c++", "c#"
inline std::vector<std::string> tokenize(const std::string& raw_text) {
    // lower-case, and "don't" -> "dont" (remove ' and the curly ’), so it is one word
    std::string text;
    std::string lowered = to_lower(raw_text);
    for (size_t i = 0; i < lowered.size(); i++) {
        if (lowered[i] == '\'') continue;
        if (lowered.compare(i, 3, "\xE2\x80\x99") == 0) { i += 2; continue; }   // ’
        text += lowered[i];
    }

    std::vector<std::string> words;
    size_t n = text.size();
    size_t i = 0;
    while (i < n) {
        // Special case: ".net" (when the next character is not a letter or digit)
        if (text.compare(i, 4, ".net") == 0) {
            bool end_of_word = (i + 4 == n) ||
                !(is_letter_or_digit(text[i + 4]) || text[i + 4] == '_' || (unsigned char)text[i + 4] >= 0x80);
            if (end_of_word) {
                words.push_back(".net");
                i += 4;
                continue;
            }
        }
        if (!is_letter_or_digit(text[i])) {        // not the start of a word: skip it
            i++;
            continue;
        }
        size_t start = i;
        while (i < n && is_letter_or_digit(text[i])) i++;               // python
        while (i + 1 < n && (text[i] == '.' || text[i] == '_') && is_letter_or_digit(text[i + 1])) {
            i++;                                                         // node . js
            while (i < n && is_letter_or_digit(text[i])) i++;
        }
        while (i < n && (text[i] == '+' || text[i] == '#')) i++;        // c++  c#
        std::string word = text.substr(start, i - start);
        if ((int)word.size() <= MAX_WORD_LENGTH) words.push_back(word);
    }
    return words;
}

// Tags are already single words such as "design-patterns" or "c#".
// We tokenize each tag so "design-patterns" also matches "design" and "patterns".
inline std::vector<std::string> tokenize_tags(const std::vector<std::string>& tags) {
    std::vector<std::string> words;
    for (const std::string& tag : tags)
        for (const std::string& word : tokenize(tag)) words.push_back(word);
    return words;
}
