// ranking.h - gives every matching document ONE number: its score.
// Results are shown from the highest score to the lowest.
//
// Owner: Member 2 - Muhammad Saad Murtaza
//
//     score = text relevance            (does the document talk about the query?)
//           + proximity bonus           (are the query words close together?)
//           + metadata score            (is it a good, popular, answered, recent post?)
//
// 1) TEXT RELEVANCE - BM25, the standard formula used by real search engines,
//    applied to our weighted hit counts.  For every query word:
//
//        weighted_tf = 4 x title hits + 3 x tag hits + 1 x body hits + 0.5 x answer hits
//        idf         = log(1 + (N - df + 0.5) / (df + 0.5))
//        word score  = idf x weighted_tf x (k1 + 1) / (weighted_tf + k1 x (1 - b + b x length / avg_length))
//
//    - idf is large for RARE words and close to 0 for words in almost every
//      document ("the", "and"), so common words count for very little.
//    - weighted_tf: a hit in the title or tags is worth more than in the body.
//    - the fraction gives diminishing returns: the 20th occurrence of a word
//      adds much less than the 2nd, and very long documents are penalised a bit.
//
// 2) PROXIMITY - for queries with several words, find the SMALLEST window of
//    the document that contains every query word (smallest_window below).
//    bonus = W_PROXIMITY x (number of words / window size)
//    -> words right next to each other ("binary search") get the full bonus.
//
// 3) METADATA (4 fields from the dump; the project needs at least 2):
//        votes     W_VOTES  x log(1 + score)      negative scores push down
//        views     W_VIEWS  x log10(1 + views)
//        answered  W_ACCEPTED if it has an accepted answer, else W_ANSWERED if any answer
//        recency   W_RECENCY x (0 for the oldest post ... 1 for the newest)
//    Logarithms stop a post with 1,000,000 views from beating everything else.
//
// All weights live in config.h.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <queue>
#include <tuple>
#include <vector>

#include "../config.h"

// Inverse document frequency: rare words get large values.
inline double idf(long long df, long long total_docs) {
    return std::log(1 + (total_docs - df + 0.5) / (df + 0.5));
}

// The text part of the score for ONE word in ONE document (without idf).
// counts = title, tags, body, answers
inline double bm25(const uint32_t counts[NUM_FIELDS], double doc_length, double avg_length) {
    double weighted_tf = 0;
    for (int field = 0; field < NUM_FIELDS; field++) weighted_tf += FIELD_WEIGHTS[field] * counts[field];
    if (weighted_tf == 0) return 0.0;
    double length_norm = BM25_K1 * (1 - BM25_B + BM25_B * doc_length / avg_length);
    return weighted_tf * (BM25_K1 + 1) / (weighted_tf + length_norm);
}

inline double metadata_score(long long votes, long long views, bool accepted, long long answer_count,
                             long long created, long long oldest, long long newest) {
    double score = 0.0;
    if (votes > 0) score += W_VOTES * std::log(1.0 + votes);
    else if (votes < 0) score -= W_VOTES * std::log(1.0 - votes);
    score += W_VIEWS * std::log10(1.0 + views);
    if (accepted) score += W_ACCEPTED;
    else if (answer_count > 0) score += W_ANSWERED;
    if (created && newest > oldest) {
        double recency = (double)(created - oldest) / (double)(newest - oldest);
        score += W_RECENCY * std::min(1.0, std::max(0.0, recency));
    }
    return score;
}

// Smallest span of positions that contains at least one position from
// EVERY list.  Each list is sorted.  Returns the span length (end - start + 1),
// or 0 if some list is empty (then there is no window).
//
// Example: "binary" at [3, 40], "search" at [4, 90]  ->  window [3, 4]  ->  2
//
// Algorithm ("smallest range covering k lists"): keep one pointer per list in
// a min-heap.  The window is [smallest pointer, largest pointer].  Repeatedly
// move the smallest pointer forward, because only that can shrink the window.
// O(P log k) for P positions in k lists.
inline long smallest_window(const std::vector<std::vector<uint32_t>>& position_lists) {
    if (position_lists.empty()) return 0;
    for (const auto& positions : position_lists)
        if (positions.empty()) return 0;

    // (position, which list, index in that list) - a MIN-heap
    typedef std::tuple<long, size_t, size_t> Item;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> heap;
    long current_max = 0;
    for (size_t k = 0; k < position_lists.size(); k++) {
        heap.push({(long)position_lists[k][0], k, 0});
        current_max = std::max(current_max, (long)position_lists[k][0]);
    }
    long best = current_max - std::get<0>(heap.top()) + 1;
    long words = (long)position_lists.size();
    while (true) {
        auto [smallest, k, i] = heap.top();
        heap.pop();
        best = std::min(best, current_max - smallest + 1);
        if (best == words) return best;                       // cannot get better than "all adjacent"
        if (i + 1 == position_lists[k].size()) return best;   // this list is used up
        long next = (long)position_lists[k][i + 1];
        current_max = std::max(current_max, next);
        heap.push({next, k, i + 1});
    }
}

inline double proximity_bonus(long window, size_t number_of_words) {
    if (window == 0 || number_of_words < 2) return 0.0;
    return W_PROXIMITY * (double)number_of_words / (double)window;
}
