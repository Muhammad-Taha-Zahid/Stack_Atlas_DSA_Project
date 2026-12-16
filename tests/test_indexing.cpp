// test_indexing.cpp - deliverables 1 and 2: tokenizer, parser, lexicon, forward index, inverted index, barrels.
//
// Build and run: ./build.sh  then  ./test_indexing   (see test_helpers.h)
#include "test_helpers.h"

// ---------------------------------------------------------------------------
// Tokenizer, parser, lexicon, forward index, inverted index, barrels
// ---------------------------------------------------------------------------
void test_tokenizer_and_parser() {
    CHECK(tokenize("How do I use C++ templates with Node.js?") ==
          std::vector<std::string>({"how", "do", "i", "use", "c++", "templates", "with", "node.js"}));
    CHECK(tokenize("C# and .NET") == std::vector<std::string>({"c#", "and", ".net"}));
    CHECK(tokenize("don't stop.") == std::vector<std::string>({"dont", "stop"}));
    CHECK(strip_html("<p>a &amp;   <b>b</b></p>") == "a & b");
    // links keep their address, so the website can make them clickable
    CHECK(strip_html("<a href=\"https://x.org/a?b=1&amp;c=2\">the docs</a>") == "the docs (https://x.org/a?b=1&c=2)");
    CHECK(strip_html("<a href=\"https://x.org\">https://x.org</a>") == "https://x.org");   // address already visible
    CHECK(strip_html("<a href=\"/relative\">here</a>") == "here");                         // only http(s) links
    CHECK(parse_tags("|java|design-patterns|") == std::vector<std::string>({"java", "design-patterns"}));
    CHECK(parse_tags("<java><design-patterns>") == std::vector<std::string>({"java", "design-patterns"}));
    CHECK(parse_date("2010-09-01T19:34:48.000") == 1283369688);
}

void test_index_files(const std::string& dir) {
    DocStore store(dir);
    CHECK(store.size() == 8);                                   // 8 questions; tag wiki row skipped
    Json first = store.get(0);
    CHECK(first.get("post_id").as_int() == 1);
    CHECK(first.get("answers").size() == 3);                    // answers attached to their question
    CHECK(starts_with(first.get("answers").items[0].as_string(), "Use a tree"));   // accepted answer first
    CHECK(store.meta.accepted[0] == 1);

    Lexicon lexicon = Lexicon::load(join_path(dir, LEXICON_FILE));
    int tree = lexicon.get_id("tree");
    CHECK(lexicon.words[tree] == "tree" && lexicon.df[tree] == 1 && lexicon.cf[tree] >= 3);
    CHECK(lexicon.get_id("not-a-word") == -1);

    // forward index: documents in order; "binary" is the first word of the first title
    std::ifstream file(join_path(dir, FORWARD_INDEX_FILE), std::ios::binary);
    std::vector<uint32_t> record;
    std::vector<std::vector<uint32_t>> records;
    while (read_forward_record(file, record)) records.push_back(record);
    CHECK(records.size() == 8);
    for (size_t d = 0; d < records.size(); d++) CHECK(records[d][0] == d);
    for (const ForwardEntry& e : decode_record(records[0]))
        if ((int)e.word_id == lexicon.get_id("binary")) CHECK(e.counts[0] == 1 && e.positions[0] == 0);

    // Rebuild the inverted index by hand from the forward index and compare every posting.
    std::map<uint32_t, std::vector<std::pair<uint32_t, ForwardEntry>>> expected;
    for (const auto& r : records)
        for (const ForwardEntry& e : decode_record(r)) expected[e.word_id].push_back({r[0], e});
    BarrelReader reader(dir);
    bool all_same = true;
    for (size_t word_id = 0; word_id < lexicon.size(); word_id++) {
        PostingListPtr postings = reader.get((int)word_id);
        const auto& want = expected[(uint32_t)word_id];
        if (!postings || postings->size() != want.size() || (long long)postings->size() != lexicon.df[word_id]) { all_same = false; continue; }
        for (size_t i = 0; i < want.size(); i++) {
            if (postings->doc_ids[i] != want[i].first || postings->positions_of(i) != want[i].second.positions) all_same = false;
            for (int f = 0; f < NUM_FIELDS; f++)
                if (postings->field_count(i, f) != want[i].second.counts[f]) all_same = false;
        }
    }
    CHECK(all_same);

    // A query reads only the barrel it needs; the second time comes from the LRU cache.
    BarrelReader fresh(dir);
    fresh.get(lexicon.get_id("git"));
    CHECK(fresh.barrel_reads == 1 && fresh.directory_cache->size() == 1);
    fresh.get(lexicon.get_id("git"));
    CHECK(fresh.barrel_reads == 1);
}

void test_barrel_boundaries_are_balanced() {
    std::vector<long long> df = {100, 50, 1, 1, 1, 1, 30, 30, 30, 30, 1, 1};
    std::vector<int> boundaries = choose_boundaries(df, 3);
    CHECK(boundaries.size() == 3 && boundaries[0] == 0 && std::is_sorted(boundaries.begin(), boundaries.end()));
    CHECK(barrel_of(0, boundaries) == 0);
    CHECK(barrel_of((int)df.size() - 1, boundaries) == 2);
    CHECK(barrel_of(10000, boundaries) == 2);                    // new words always go to the last barrel
}

void test_posting_list_round_trip_and_concat() {
    PostingList a;
    uint32_t c1[4] = {1, 0, 2, 0}, c2[4] = {0, 0, 1, 0}, c3[4] = {0, 1, 0, 0};
    a.add(1, c1, {0, 5, 9});
    a.add(4, c2, {12});
    PostingList b = PostingList::from_bytes(a.to_bytes().data());
    CHECK(b.doc_ids == DocList({1, 4}) && b.positions_of(0) == std::vector<uint32_t>({0, 5, 9}));
    PostingList c;
    c.add(9, c3, {3});
    PostingList joined = b.concat(c);
    CHECK(joined.doc_ids == DocList({1, 4, 9}) && joined.positions_of(2) == std::vector<uint32_t>({3}));
    CHECK(joined.find(4) == 1 && joined.find(5) == -1);
}

int main() {
    test_tokenizer_and_parser();
    test_barrel_boundaries_are_balanced();
    test_posting_list_round_trip_and_concat();
    test_index_files(fresh_index("files"));
    return finish_tests("indexing");
}
