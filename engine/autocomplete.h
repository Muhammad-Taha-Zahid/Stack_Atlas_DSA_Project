// autocomplete.h - suggestions while the user types, and "did you mean".
//
// Owner: Member 3 - Muhammad Asadullah
//
// Three sources:
//     word trie    every word of the lexicon that appears in at least
//                  AUTOCOMPLETE_MIN_DF documents, weighted by its df
//                  (words in more documents are suggested first)
//     query trie   every query users have searched before (the query log),
//                  weighted by how many times it was searched
//
//     word pairs   for every word, the words that most often FOLLOW it in
//                  question titles ("unit" -> testing, test, tests ...),
//                  counted once at build time (bigrams.tsv)
//
// For the text "unit te" we suggest:
//     1. past queries that start with "unit te"            (query trie)
//     2. "unit " + words that often follow "unit" and
//        start with "te"  -> "unit testing", "unit tests"   (word pairs)
//     3. "unit " + any word that starts with "te"          (word trie)
//
// Without the word pairs, "unit t" would suggest "unit the", "unit to" -
// real words, but useless.  All lookups are O(length of the text), so
// suggestions take well under a millisecond (target: 100 ms).
//
// The query log is a text file with one past query per line.  It survives
// restarts, so popular searches keep being suggested.
#pragma once
#include <algorithm>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../config.h"
#include "json.h"
#include "lexicon.h"
#include "tokenizer.h"
#include "trie.h"

const int MIN_DF_FOR_CORRECTION = 3;
const size_t MIN_SUGGESTIONS = 3;    // the project description asks for 3-5 suggestions
const size_t MAX_FOLLOWERS = 20;     // keep the 20 most common next words of every word
const int MIN_PAIR_COUNT = 2;        // a pair seen only once is not worth suggesting

// (count, next word)
typedef std::vector<std::pair<long long, std::string>> Followers;

// "  How to   SORT a List " -> "how to sort a list" (same rules as the index)
inline std::string normalize(const std::string& text) {
    return join(tokenize(text), " ");
}

// Most common first; equal counts in alphabetical order.
inline void sort_followers(Followers& followers) {
    std::sort(followers.begin(), followers.end(), [](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first > b.first;
        return a.second < b.second;
    });
}

// Count word pairs in all question titles and write the most common
// followers of every word:   unit<TAB>testing<TAB>41
inline size_t build_bigrams(const std::string& documents_path, const std::string& out_path) {
    std::map<std::pair<std::string, std::string>, long long> pairs;
    std::ifstream documents(documents_path, std::ios::binary);
    std::string line;
    while (std::getline(documents, line)) {
        std::vector<std::string> words = tokenize(Json::parse(line).get("title").as_string());
        for (size_t i = 0; i + 1 < words.size(); i++) pairs[{words[i], words[i + 1]}]++;
    }
    std::map<std::string, Followers> followers;     // std::map: words in alphabetical order
    for (const auto& entry : pairs)
        if (entry.second >= MIN_PAIR_COUNT) followers[entry.first.first].push_back({entry.second, entry.first.second});
    std::ofstream out(out_path, std::ios::binary);
    for (auto& entry : followers) {
        sort_followers(entry.second);
        for (size_t i = 0; i < entry.second.size() && i < MAX_FOLLOWERS; i++)
            out << entry.first << '\t' << entry.second[i].second << '\t' << entry.second[i].first << '\n';
    }
    return followers.size();
}

// One suggestion: the text, and where it came from (history / phrase / word).
struct Suggestion {
    std::string text, source;
};

class Autocomplete {
public:
    const Lexicon& lexicon;
    std::vector<std::string> sorted_words;                  // for rare_completions
    std::unordered_map<std::string, Followers> followers;   // word -> most common next words
    Trie word_trie{AUTOCOMPLETE_SUGGESTIONS};
    Trie query_trie{AUTOCOMPLETE_SUGGESTIONS};
    std::unordered_map<std::string, long long> query_counts;
    std::string query_log_path;
    std::mutex log_lock;

    Autocomplete(const Lexicon& lexicon, const std::string& query_log_path, const std::string& bigrams_path)
        : lexicon(lexicon), query_log_path(query_log_path) {
        sorted_words = lexicon.words;
        std::sort(sorted_words.begin(), sorted_words.end());

        std::ifstream bigrams(bigrams_path, std::ios::binary);
        std::string line;
        while (std::getline(bigrams, line)) {
            size_t tab1 = line.find('\t'), tab2 = line.find('\t', tab1 + 1);
            if (tab2 == std::string::npos) continue;
            followers[line.substr(0, tab1)].push_back(
                {std::stoll(line.substr(tab2 + 1)), line.substr(tab1 + 1, tab2 - tab1 - 1)});
        }

        for (size_t word_id = 0; word_id < lexicon.size(); word_id++)
            if (lexicon.df[word_id] >= AUTOCOMPLETE_MIN_DF) word_trie.insert(lexicon.words[word_id], lexicon.df[word_id]);
        word_trie.finalize();

        std::ifstream log(query_log_path, std::ios::binary);
        std::vector<std::string> order;      // queries in the order first seen
        while (std::getline(log, line)) {
            std::string query = strip(line);
            if (query.empty()) continue;
            if (query_counts[query]++ == 0) order.push_back(query);
        }
        for (const std::string& query : order) query_trie.insert(query, query_counts[query]);
        query_trie.finalize();
    }

    // ---- suggestions ------------------------------------------------------------
    // Up to `limit` completions of what the user has typed so far.
    std::vector<Suggestion> suggest(const std::string& text, size_t limit = AUTOCOMPLETE_SUGGESTIONS) const {
        std::string typed = to_lower(text);
        typed.erase(0, typed.find_first_not_of(" \t\n\r"));     // remove spaces at the start
        if (typed.empty()) return {};
        std::string normalized = normalize(typed);
        bool ends_with_space = ends_with(typed, " ");
        std::vector<Suggestion> suggestions;

        // 1. Past queries starting with the typed text.
        if (!normalized.empty()) {
            std::string prefix = normalized + (ends_with_space ? " " : "");
            for (const auto& entry : query_trie.complete(prefix))
                if (entry.second != normalized) suggestions.push_back({entry.second, "history"});
        }

        std::vector<std::string> words = split_on_spaces(normalized);
        std::vector<std::string> done = words;        // finished words
        std::string unfinished;                       // the word still being typed
        if (!ends_with_space && !words.empty()) {
            unfinished = words.back();
            done.pop_back();
        }
        std::string before = join(done, " ");

        // 2. Words that often follow the previous word (from titles).
        if (!done.empty()) {
            auto found = followers.find(done.back());
            if (found != followers.end())
                for (const auto& entry : found->second)
                    if (starts_with(entry.second, unfinished)) suggestions.push_back({before + " " + entry.second, "phrase"});
        }

        // 2b. The last word looks finished ("how to"): also suggest what comes next.
        if (!unfinished.empty()) {
            auto found = followers.find(unfinished);
            if (found != followers.end())
                for (size_t i = 0; i < found->second.size() && i < 2; i++)
                    suggestions.push_back({normalized + " " + found->second[i].second, "phrase"});
        }

        // 3. Any word of the lexicon that completes the unfinished word.
        if (!unfinished.empty())
            for (const auto& entry : word_trie.complete(unfinished))
                suggestions.push_back({strip(before + " " + entry.second), "word"});

        // 4. The project asks for 3 to 5 suggestions.  If we still have fewer than 3,
        //    add more words that often follow the last word, and then rarer words
        //    with the same prefix (not in the trie, which holds only common words).
        if (suggestions.size() < MIN_SUGGESTIONS && !words.empty()) {
            auto found = followers.find(words.back());
            if (found != followers.end())
                for (const auto& entry : found->second) suggestions.push_back({normalized + " " + entry.second, "phrase"});
        }
        if (suggestions.size() < MIN_SUGGESTIONS && !unfinished.empty())
            for (const std::string& word : rare_completions(unfinished))
                suggestions.push_back({strip(before + " " + word), "word"});

        // Remove repeats, and the text the user already typed.
        std::vector<Suggestion> unique;
        std::set<std::string> seen;
        for (const Suggestion& s : suggestions) {
            if (s.text == normalized || seen.count(s.text)) continue;
            seen.insert(s.text);
            unique.push_back(s);
            if (unique.size() == limit) break;
        }
        return unique;
    }

    // Words starting with prefix, found by BINARY SEARCH in the alphabetically
    // sorted word list: all words with that prefix sit next to each other, so
    // lower_bound finds where they start in O(log V).  The most common come first.
    std::vector<std::string> rare_completions(const std::string& prefix, size_t limit = AUTOCOMPLETE_SUGGESTIONS) const {
        auto start = std::lower_bound(sorted_words.begin(), sorted_words.end(), prefix);
        std::vector<std::pair<long long, std::string>> found;     // (-df, word)
        for (auto it = start; it != sorted_words.end() && it - start < 200; ++it) {
            if (!starts_with(*it, prefix)) break;
            found.push_back({-lexicon.df[lexicon.get_id(*it)], *it});
        }
        std::sort(found.begin(), found.end());
        std::vector<std::string> result;
        for (size_t i = 0; i < found.size() && i < limit; i++) result.push_back(found[i].second);
        return result;
    }

    // Remember a search (called after every search that found something).
    void record_query(const std::string& query) {
        std::string normalized = normalize(query);
        if (normalized.empty()) return;
        long long count = ++query_counts[normalized];
        query_trie.update(normalized, count);
        if (!query_log_path.empty()) {
            std::lock_guard<std::mutex> guard(log_lock);
            std::ofstream log(query_log_path, std::ios::binary | std::ios::app);
            log << normalized << '\n';
        }
    }

    // Learn the word pairs of a newly added document's title.
    void add_title(const std::string& title) {
        std::vector<std::string> words = tokenize(title);
        for (size_t i = 0; i + 1 < words.size(); i++) {
            Followers& list = followers[words[i]];
            bool found = false;
            for (auto& entry : list)
                if (entry.second == words[i + 1]) { entry.first++; found = true; break; }
            if (!found) list.push_back({1, words[i + 1]});
            sort_followers(list);
            if (list.size() > MAX_FOLLOWERS) list.resize(MAX_FOLLOWERS);
        }
    }

    // Called for every word of a newly added document.
    void add_word(const std::string& word, long long df) {
        if (df == 1)                                   // a brand-new word: keep the list sorted
            sorted_words.insert(std::lower_bound(sorted_words.begin(), sorted_words.end(), word), word);
        if (df >= AUTOCOMPLETE_MIN_DF) word_trie.update(word, df);
    }

    // ---- spelling ---------------------------------------------------------------
    // Best replacement for a word that is not in the lexicon, or "" if none.
    // Chooses the smallest edit distance; among equals, the most common word.
    std::string correct(const std::string& word) const {
        if (word.size() < 3) return "";
        for (char c : word)
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return "";   // letters only
        int max_distance = word.size() <= 4 ? 1 : SPELLCHECK_MAX_DISTANCE;
        std::vector<SimilarWord> candidates = word_trie.similar_words(word, max_distance);
        if (candidates.empty()) return "";
        // Prefer words that are not rare themselves (rare words are often typos too).
        std::vector<SimilarWord> common;
        for (const SimilarWord& c : candidates)
            if (c.weight >= MIN_DF_FOR_CORRECTION) common.push_back(c);
        if (!common.empty()) candidates = common;
        const SimilarWord* best = &candidates[0];
        for (const SimilarWord& c : candidates)
            if (c.distance < best->distance || (c.distance == best->distance && c.weight > best->weight)) best = &c;
        return best->word;
    }
};
