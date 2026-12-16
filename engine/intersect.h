// intersect.h - combining sorted lists of document IDs.
//
// Owner: Member 2 - Muhammad Saad Murtaza
//
// Every posting list is sorted by doc ID.  That lets us combine lists much
// faster than comparing every document with every other document.
//
//     AND  (documents containing ALL words)  -> intersection
//     OR   (documents containing ANY word)   -> union
//
// Algorithms:
//     intersect_two        "two pointers", O(m + n).  Walk both lists at once
//                          and always move the pointer at the smaller doc ID.
//     intersect_galloping  when one list is MUCH shorter (m << n): for every
//                          doc in the short list, binary-search the long list,
//                          starting from where the last search ended.
//                          O(m log n) - far less than O(m + n) when n is huge.
//     intersect_many       intersect several lists, SHORTEST FIRST, so the
//                          running result is as small as possible at every step.
//     union_many           k-way merge with a min-heap, O(total x log k).
#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include <queue>
#include <tuple>
#include <vector>

typedef std::vector<uint32_t> DocList;

// If the long list is more than this many times longer, gallop.
const size_t GALLOP_RATIO = 8;

// Two-pointer intersection of two sorted lists.
inline DocList intersect_two(const DocList& a, const DocList& b) {
    DocList result;
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i] == b[j]) {          // in both lists: keep it
            result.push_back(a[i]);
            i++;
            j++;
        } else if (a[i] < b[j]) {
            i++;                     // move the pointer at the smaller doc ID
        } else {
            j++;
        }
    }
    return result;
}

// Binary-search every element of the short list in the long list.
inline DocList intersect_galloping(const DocList& short_list, const DocList& long_list) {
    DocList result;
    auto low = long_list.begin();
    for (uint32_t doc : short_list) {
        low = std::lower_bound(low, long_list.end(), doc);   // search only to the right of the last hit
        if (low == long_list.end()) break;                   // long list is used up
        if (*low == doc) result.push_back(doc);
    }
    return result;
}

// Pick the best algorithm for two sorted lists.
inline DocList intersect(const DocList& a, const DocList& b) {
    const DocList& shorter = (a.size() <= b.size()) ? a : b;
    const DocList& longer = (a.size() <= b.size()) ? b : a;
    if (shorter.empty()) return {};
    if (longer.size() > GALLOP_RATIO * shorter.size()) return intersect_galloping(shorter, longer);
    return intersect_two(shorter, longer);
}

// Intersection of several sorted lists, starting with the shortest.
inline DocList intersect_many(std::vector<const DocList*> lists) {
    if (lists.empty()) return {};
    std::stable_sort(lists.begin(), lists.end(),
                     [](const DocList* a, const DocList* b) { return a->size() < b->size(); });
    DocList result = *lists[0];
    for (size_t k = 1; k < lists.size() && !result.empty(); k++)
        result = intersect(result, *lists[k]);
    return result;
}

// Union of several sorted lists, as one sorted list without duplicates.
//
// A min-heap holds the CURRENT smallest element of every list.  We pop the
// smallest, add it to the output (unless it repeats the last one), and push
// the next element of the list it came from.
inline DocList union_many(std::vector<const DocList*> lists) {
    std::vector<const DocList*> non_empty;
    for (const DocList* list : lists)
        if (!list->empty()) non_empty.push_back(list);
    if (non_empty.empty()) return {};
    if (non_empty.size() == 1) return *non_empty[0];

    // (value, which list, index in that list) - "greater" makes it a MIN-heap
    typedef std::tuple<uint32_t, size_t, size_t> Item;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> heap;
    for (size_t k = 0; k < non_empty.size(); k++) heap.push({(*non_empty[k])[0], k, 0});

    DocList result;
    while (!heap.empty()) {
        auto [value, k, i] = heap.top();
        heap.pop();
        if (result.empty() || result.back() != value) result.push_back(value);
        if (i + 1 < non_empty[k]->size()) heap.push({(*non_empty[k])[i + 1], k, i + 1});
    }
    return result;
}
