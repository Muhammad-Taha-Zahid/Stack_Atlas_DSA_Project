// test_algorithms.cpp - our own data structures and algorithms, checked against simple brute force.
//
// Build and run: ./build.sh  then  ./test_algorithms   (see test_helpers.h)
#include "test_helpers.h"

// ---------------------------------------------------------------------------
// Our own data structures and algorithms, checked against brute force
// ---------------------------------------------------------------------------
void test_intersections_match_sets() {
    std::mt19937 random(7);
    for (int round = 0; round < 200; round++) {
        DocList a = random_sorted(random, random() % 51, 300);
        DocList b = random_sorted(random, random() % 401, 1000);
        DocList c = random_sorted(random, random() % 201, 1000);
        DocList ab, abc, all;
        std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(ab));
        std::set_intersection(ab.begin(), ab.end(), c.begin(), c.end(), std::back_inserter(abc));
        std::set<uint32_t> together(a.begin(), a.end());
        together.insert(b.begin(), b.end());
        together.insert(c.begin(), c.end());
        all.assign(together.begin(), together.end());
        CHECK(intersect_two(a, b) == ab);
        CHECK(intersect_galloping(a, b) == ab);
        CHECK(intersect_many({&a, &b, &c}) == abc);
        CHECK(union_many({&a, &b, &c}) == all);
    }
}

void test_lru_cache_evicts_least_recent() {
    LRUCache<std::string, int> cache(2);
    int value = 0;
    cache.put("a", 1);
    cache.put("b", 2);
    CHECK(cache.get("a", value) && value == 1);   // "a" is now the most recent
    cache.put("c", 3);                            // evicts "b"
    CHECK(!cache.get("b", value));
    CHECK(cache.get("a", value) && value == 1);
    CHECK(cache.get("c", value) && value == 3);
    CHECK(cache.size() == 2);
}

void test_trie_top_k_and_update() {
    Trie trie(3);
    std::vector<std::pair<std::string, int>> words = {{"sort", 50}, {"sorting", 40}, {"sorted", 30}, {"sore", 5}, {"search", 99}};
    for (const auto& w : words) trie.insert(w.first, w.second);
    trie.finalize();
    auto names = [&](const std::string& prefix) {
        std::vector<std::string> list;
        for (const auto& c : trie.complete(prefix)) list.push_back(c.second);
        return list;
    };
    CHECK(names("sor") == std::vector<std::string>({"sort", "sorting", "sorted"}));
    CHECK(names("s") == std::vector<std::string>({"search", "sort", "sorting"}));
    trie.update("sore", 100);                     // "sore" becomes the most popular
    CHECK(trie.complete("sor")[0].first == 100 && trie.complete("sor")[0].second == "sore");
    CHECK(trie.complete("xyz").empty());
}

int edit_distance(const std::string& a, const std::string& b) {   // the slow, simple way
    std::vector<std::vector<int>> d(a.size() + 1, std::vector<int>(b.size() + 1));
    for (size_t i = 0; i <= a.size(); i++) d[i][0] = (int)i;
    for (size_t j = 0; j <= b.size(); j++) d[0][j] = (int)j;
    for (size_t i = 1; i <= a.size(); i++)
        for (size_t j = 1; j <= b.size(); j++)
            d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (a[i - 1] != b[j - 1])});
    return d[a.size()][b.size()];
}

void test_trie_spelling_matches_brute_force() {
    std::vector<std::string> words = {"search", "searching", "sea", "seat", "march", "starch", "research", "serial"};
    Trie trie;
    for (const std::string& w : words) trie.insert(w, 1);
    std::set<std::string> found, expected;
    for (const SimilarWord& s : trie.similar_words("serach", 2)) found.insert(s.word);
    for (const std::string& w : words)
        if (edit_distance("serach", w) <= 2) expected.insert(w);
    CHECK(found == expected);
}

void test_smallest_window() {
    CHECK(smallest_window({{3, 40}, {4, 90}}) == 2);
    CHECK(smallest_window({{1, 50}, {20, 60}, {55}}) == 11);     // [50, 60]
    CHECK(smallest_window({{5}, {}}) == 0);                       // no window
}

void test_ranking_behaviour() {
    uint32_t title[4] = {1, 0, 0, 0}, body[4] = {0, 0, 1, 0}, body20[4] = {0, 0, 20, 0};
    CHECK(idf(1, 1000) > idf(500, 1000) && idf(500, 1000) > 0);  // rare words matter more
    CHECK(bm25(title, 100, 100) > bm25(body, 100, 100));          // title beats body
    CHECK(bm25(body, 50, 100) > bm25(body, 500, 100));            // shorter doc wins
    CHECK(bm25(body20, 100, 100) < 20 * bm25(body, 100, 100));    // diminishing returns
}

int main() {
    test_intersections_match_sets();
    test_lru_cache_evicts_least_recent();
    test_trie_top_k_and_update();
    test_trie_spelling_matches_brute_force();
    test_smallest_window();
    test_ranking_behaviour();
    return finish_tests("algorithms");
}
