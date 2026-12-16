// search.h - answers a query: finds, scores and sorts matching documents.
//
// Owner: Member 2 - Muhammad Saad Murtaza
//
// The steps for a query such as "binary search tree":
//
//  1. TOKENISE the query with the same tokenizer as the documents
//         -> ["binary", "search", "tree"]
//  2. SPELLING: a word that is not in the lexicon is replaced by the closest
//     known word ("serach" -> "search"), and the user is told.
//  3. GROUPS: every query word becomes a group of terms.  Normally a group is
//     just the word itself.  In semantic mode it also holds similar words
//     ("tree" -> tree, trees, branch ...) with lower weights.
//  4. POSTINGS: fetch the posting list of every term (barrels + new documents).
//  5. MATCH: a document matches when it contains every group (AND).
//     We intersect the sorted doc-ID lists, shortest first (intersect.h).
//     Unless the user asked for "all words only", we ALSO accept every document that
//     contains at least one of the words (relaxed matching), so no result is hidden;
//     they are always ranked after the documents that contain all of them.
//  6. SCORE every match (ranking.h): BM25 text score + metadata score.
//     The metadata score does not depend on the query, so it is computed once
//     per document when the engine starts (engine.quality) - not per search.
//  7. TOP K with a partial sort, then RE-RANK only the best RERANK_DEPTH
//     documents with the more expensive proximity bonus.
//  8. Build the results page: title, link, highlighted snippet, metadata.
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <set>
#include <string>
#include <tuple>
#include <unordered_set>
#include <vector>

#include "engine.h"
#include "intersect.h"
#include "ranking.h"
#include "tokenizer.h"

const size_t MAX_QUERY_WORDS = 12;
const size_t SNIPPET_WORDS = 36;
const size_t SNIPPET_SCAN_WORDS = 5000;

// One word we look for, with its weight and posting list.
struct Term {
    std::string word;
    int word_id;
    double weight;
    PostingListPtr postings;
    double idf;
    size_t cursor = 0;       // where the last binary search ended (documents come in order)
};

// One query word and the terms that can stand for it.
struct Group {
    std::string word;
    std::vector<Term> terms;
    DocList doc_ids;         // documents that contain ANY of the terms

    void finish() {
        std::vector<const DocList*> lists;
        for (const Term& term : terms) lists.push_back(&term.postings->doc_ids);
        doc_ids = union_many(lists);
    }
};

// One matching document.  Sorted by (full match, score, newer first, doc ID).
struct Candidate {
    int is_full;
    double score;
    long long created;
    uint32_t doc_id;

    bool operator>(const Candidate& other) const {
        return std::tie(is_full, score, created, doc_id) > std::tie(other.is_full, other.score, other.created, other.doc_id);
    }
};

inline std::vector<std::string> unique_words(const std::vector<std::string>& words) {
    std::vector<std::string> unique;
    std::set<std::string> seen;
    for (const std::string& word : words)
        if (seen.insert(word).second) unique.push_back(word);
    return unique;
}

inline Json make_result(const Json& doc, double score, bool matched_all, const std::set<std::string>& highlight_words);

// "cs" -> its host name; documents without a site (added by users) use SITE_URL.
inline std::string site_host(const std::string& key) {
    int i = site_index(key);
    return i == SITE_USER ? SITE_URL.substr(SITE_URL.find("//") + 2) : std::string(SITES[i].host);
}
inline std::string site_name(const std::string& key) {
    int i = site_index(key);
    return i == SITE_USER ? "Added by you" : std::string(SITES[i].name);
}

// All positions (sorted) where any term of the group occurs in doc_id.
inline std::vector<uint32_t> group_positions(const Group& group, uint32_t doc_id) {
    std::vector<uint32_t> positions;
    for (const Term& term : group.terms) {
        long i = term.postings->find(doc_id);
        if (i >= 0) {
            std::vector<uint32_t> more = term.postings->positions_of(i);
            positions.insert(positions.end(), more.begin(), more.end());
        }
    }
    std::sort(positions.begin(), positions.end());
    return positions;
}

inline Json search_documents(SearchEngine& engine, const std::string& query, int page, int size, bool semantic,
                      bool all_words_only, const std::string& site) {
    auto start = std::chrono::steady_clock::now();
    const Lexicon& lexicon = engine.lexicon;
    DocStore& store = *engine.docstore;
    long long total_docs = (long long)store.size();
    std::vector<std::string> words = unique_words(tokenize(query));
    if (words.size() > MAX_QUERY_WORDS) words.resize(MAX_QUERY_WORDS);

    Json response = Json::object();
    response.set("query", query);
    response.set("used_query", join(words, " "));
    response.set("corrected", false);
    response.set("semantic", semantic);
    response.set("expansions", Json::object());
    response.set("missing_words", Json::array());
    response.set("total", 0);
    response.set("full_matches", 0);
    response.set("partial_matches", 0);
    response.set("all_words_only", all_words_only);
    response.set("site", site);
    response.set("sites", Json::array());
    response.set("highlight", Json::array());
    response.set("page", page);
    response.set("size", size);
    response.set("pages", 0);
    response.set("results", Json::array());
    response.set("took_ms", 0.0);

    auto finish = [&]() {
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        response.set("took_ms", std::round(ms * 100) / 100);
        return response;
    };
    if (words.empty()) return finish();

    // ---- 2. spelling ---------------------------------------------------------
    std::vector<std::string> used;
    for (const std::string& word : words) {
        int word_id = lexicon.get_id(word);
        if (word_id == -1 || lexicon.df[word_id] == 0) {
            std::string fixed = engine.autocomplete->correct(word);
            if (!fixed.empty() && std::find(used.begin(), used.end(), fixed) == used.end()) {
                used.push_back(fixed);
                response.set("corrected", true);
                continue;
            }
        }
        used.push_back(word);
    }
    response.set("used_query", join(used, " "));

    // ---- 3 + 4. groups, terms and posting lists ------------------------------
    std::vector<Group> groups;
    Json expansions = Json::object();
    Json missing = Json::array();
    for (const std::string& word : used) {
        Group group;
        group.word = word;
        std::vector<std::pair<std::string, double>> candidates = {{word, 1.0}};
        if (semantic) {
            auto neighbours = engine.semantic->neighbours(word, lexicon);
            if (!neighbours.empty()) {
                Json list = Json::array();
                for (const auto& n : neighbours) {
                    Json pair = Json::array();
                    pair.push(Json(n.first));
                    pair.push(Json(n.second));
                    list.push(pair);
                }
                expansions.set(word, list);
            }
            for (const auto& n : neighbours) candidates.push_back({n.first, SEMANTIC_WEIGHT * n.second});
        }
        for (const auto& candidate : candidates) {
            int word_id = lexicon.get_id(candidate.first);
            PostingListPtr postings = (word_id != -1) ? engine.postings(word_id) : nullptr;
            if (postings && postings->size() > 0) {
                Term term;
                term.word = candidate.first;
                term.word_id = word_id;
                term.weight = candidate.second;
                term.postings = postings;
                term.idf = idf(lexicon.df[word_id], total_docs);
                group.terms.push_back(term);
            }
        }
        if (!group.terms.empty()) group.finish();
        else missing.push(Json(word));
        groups.push_back(group);
    }
    response.set("expansions", expansions);
    response.set("missing_words", missing);

    std::vector<Group*> found;               // groups that exist in the index
    for (Group& group : groups)
        if (!group.terms.empty()) found.push_back(&group);
    if (found.empty()) return finish();

    // ---- 5. matching -----------------------------------------------------------
    DocList full;                            // documents with ALL the words
    if (found.size() == groups.size()) {
        std::vector<const DocList*> lists;
        for (Group* group : found) lists.push_back(&group->doc_ids);
        full = intersect_many(lists);
    }                                        // else: some word exists nowhere -> no document has all words

    DocList relaxed;                         // documents with only SOME of the words
    if (groups.size() > 1 && !all_words_only) {          // always: partial matches come AFTER the full ones
        double limit = RELAXED_MAX_DF_RATIO * total_docs;
        std::vector<const DocList*> informative;   // skip groups made only of very common words
        for (Group* group : found) {
            size_t shortest = group->terms[0].postings->size();
            for (const Term& term : group->terms) shortest = std::min(shortest, term.postings->size());
            if (shortest <= limit) informative.push_back(&group->doc_ids);
        }
        if (!informative.empty()) {
            std::unordered_set<uint32_t> full_set(full.begin(), full.end());
            for (uint32_t doc : union_many(informative))
                if (!full_set.count(doc)) relaxed.push_back(doc);
        }
    }

    // ---- 5b. sites: count the matches of every site, then keep only the chosen site -------
    {
        long long counts[NUM_SITES + 1] = {0};
        for (const DocList* list : {&full, &relaxed})
            for (uint32_t doc : *list) {
                int s = store.meta.site[doc];
                counts[s == SITE_USER ? NUM_SITES : s]++;
            }
        Json site_counts = Json::array();
        for (int i = 0; i <= NUM_SITES; i++) {
            if (counts[i] == 0) continue;
            Json entry = Json::object();
            entry.set("key", i == NUM_SITES ? std::string("user") : std::string(SITES[i].key));
            entry.set("name", i == NUM_SITES ? std::string("Added by you") : std::string(SITES[i].name));
            entry.set("count", counts[i]);
            site_counts.push(entry);
        }
        response.set("sites", site_counts);
        if (!site.empty()) {
            int wanted = site == "user" ? SITE_USER : site_index(site);
            for (DocList* list : {&full, &relaxed}) {
                DocList kept;
                for (uint32_t doc : *list)
                    if (store.meta.site[doc] == wanted) kept.push_back(doc);
                *list = kept;
            }
        }
    }

    // ---- 6. scoring --------------------------------------------------------------
    double avg_length = engine.avg_length;
    const std::vector<uint32_t>& lengths = store.meta.length;
    const std::vector<int64_t>& created = store.meta.created;
    std::vector<Candidate> scored;
    for (int is_full = 1; is_full >= 0; is_full--) {
        const DocList& doc_list = is_full ? full : relaxed;
        for (Group* group : found)
            for (Term& term : group->terms) term.cursor = 0;
        for (uint32_t doc_id : doc_list) {
            double length = lengths[doc_id];
            double text = 0.0;
            int matched = 0;
            for (Group* group : found) {
                double best = 0.0;                    // best term of this group
                for (Term& term : group->terms) {
                    long i = term.postings->find(doc_id, term.cursor);
                    if (i >= 0) {
                        term.cursor = (size_t)i;
                        uint32_t counts[NUM_FIELDS];
                        for (int f = 0; f < NUM_FIELDS; f++) counts[f] = term.postings->field_count(i, f);
                        double value = term.weight * term.idf * bm25(counts, length, avg_length);
                        best = std::max(best, value);
                    }
                }
                if (best > 0) {
                    text += best;
                    matched++;
                }
            }
            if (!is_full) text *= (double)matched / groups.size();
            scored.push_back({is_full, text + engine.quality[doc_id], created[doc_id], doc_id});
        }
    }

    // ---- 7. top K + proximity re-ranking ----------------------------------------
    size_t depth = std::min(scored.size(), (size_t)std::max(RERANK_DEPTH, page * size));
    std::vector<Candidate> top = scored;
    std::partial_sort(top.begin(), top.begin() + depth, top.end(), std::greater<Candidate>());
    top.resize(depth);
    if (found.size() > 1) {
        for (Candidate& c : top) {
            if (!c.is_full) continue;
            std::vector<std::vector<uint32_t>> position_lists;
            for (Group* group : found) position_lists.push_back(group_positions(*group, c.doc_id));
            c.score += proximity_bonus(smallest_window(position_lists), found.size());
        }
        std::sort(top.begin(), top.end(), std::greater<Candidate>());
    }

    response.set("total", (long long)scored.size());
    response.set("full_matches", (long long)full.size());
    response.set("partial_matches", (long long)relaxed.size());
    response.set("pages", (long long)((scored.size() + size - 1) / size));

    // ---- 8. results page -----------------------------------------------------------
    std::set<std::string> highlight_words;
    for (Group* group : found)
        for (const Term& term : group->terms) highlight_words.insert(term.word);
    Json highlight_list = Json::array();
    for (const std::string& word : highlight_words) highlight_list.push(Json(word));
    response.set("highlight", highlight_list);         // the page also highlights the full document with these
    Json results = Json::array();
    for (size_t r = (size_t)(page - 1) * size; r < top.size() && r < (size_t)page * size; r++)
        results.push(make_result(store.get((int)top[r].doc_id), top[r].score, top[r].is_full == 1, highlight_words));
    response.set("results", results);
    return finish();
}

// ---------------------------------------------------------------------------
// Results and snippets
// ---------------------------------------------------------------------------
// Does this piece of text contain one of the query words?
inline bool is_hit(const std::string& chunk, const std::set<std::string>& highlight_words) {
    for (const std::string& word : tokenize(chunk))
        if (highlight_words.count(word)) return true;
    return false;
}

inline Json segment(const std::string& text, bool hit) {
    Json piece = Json::object();
    piece.set("text", text);
    piece.set("hit", hit);
    return piece;
}

// Join words into [{"text": ..., "hit": true/false}] pieces for highlighting.
inline Json segments(const std::vector<std::string>& chunks, const std::vector<bool>& flags, size_t from, size_t to) {
    Json pieces = Json::array();
    for (size_t i = from; i < to; i++) {
        const std::string& chunk = chunks[i];
        bool hit = flags[i];
        if (!pieces.items.empty() && pieces.items.back().get("hit").boolean == hit) {
            pieces.items.back().set("text", pieces.items.back().get("text").text + " " + chunk);
        } else if (pieces.items.empty()) {
            pieces.push(segment(chunk, hit));
        } else if (hit) {                             // the space stays outside the highlight
            pieces.items.back().set("text", pieces.items.back().get("text").text + " ");
            pieces.push(segment(chunk, true));
        } else {
            pieces.push(segment(" " + chunk, false));
        }
    }
    return pieces;
}

inline Json highlight(const std::string& text, const std::set<std::string>& highlight_words) {
    std::vector<std::string> chunks = split_on_spaces(text);
    std::vector<bool> flags;
    for (const std::string& chunk : chunks) flags.push_back(is_hit(chunk, highlight_words));
    return segments(chunks, flags, 0, chunks.size());
}

// The SNIPPET_WORDS-long window of the body/answers with the most query
// words in it (sliding window, O(n)).
inline Json make_snippet(const Json& doc, const std::set<std::string>& highlight_words) {
    std::vector<std::string> parts = {doc.get("body").as_string()};
    for (const Json& answer : doc.get("answers").items) parts.push_back(answer.as_string());
    std::vector<std::string> chunks = split_on_spaces(join(parts, " "));
    if (chunks.size() > SNIPPET_SCAN_WORDS) chunks.resize(SNIPPET_SCAN_WORDS);
    if (chunks.empty()) return Json::array();

    std::vector<bool> flags;
    for (const std::string& chunk : chunks) flags.push_back(is_hit(chunk, highlight_words));
    size_t window = std::min(SNIPPET_WORDS, chunks.size());
    int hits = 0;
    for (size_t i = 0; i < window; i++) hits += flags[i];
    int best_hits = hits;
    size_t best_start = 0;
    for (size_t s = 1; s + window <= chunks.size(); s++) {
        hits += (int)flags[s + window - 1] - (int)flags[s - 1];   // slide the window one word
        if (hits > best_hits) {
            best_hits = hits;
            best_start = s;
        }
    }
    if (best_hits > 0 && best_start > 0)
        best_start = best_start >= 4 ? best_start - 4 : 0;        // a little context before the first hit
    Json piece = segments(chunks, flags, best_start, best_start + window);
    if (best_start > 0) piece.items.insert(piece.items.begin(), segment("\xE2\x80\xA6 ", false));   // "… "
    if (best_start + window < chunks.size()) piece.push(segment(" \xE2\x80\xA6", false));          // " …"
    return piece;
}

// 1283361288 -> "01 Sep 2010"
inline std::string format_date(long long timestamp) {
    std::time_t t = (std::time_t)timestamp;
    std::tm* utc = std::gmtime(&t);
    if (!utc) return "";
    char buffer[32];
    std::strftime(buffer, sizeof buffer, "%d %b %Y", utc);
    return buffer;
}

inline Json make_result(const Json& doc, double score, bool matched_all, const std::set<std::string>& highlight_words) {
    long long post_id = doc.get("post_id").as_int();
    Json owner_value = doc.get("owner");
    std::string owner = owner_value.is_string() ? owner_value.text : (owner_value.truthy() ? owner_value.dump() : "");
    bool owner_is_number = !owner.empty() && owner.find_first_not_of("0123456789") == std::string::npos;
    long long created = doc.get("created").as_int();
    std::string title = doc.get("title").as_string();
    if (title.empty()) title = "(untitled)";

    Json result = Json::object();
    result.set("doc_id", doc.get("doc_id"));
    result.set("title", title);
    result.set("title_segments", highlight(title, highlight_words));
    result.set("snippet", make_snippet(doc, highlight_words));
    std::string site_key = doc.get("site").as_string();
    std::string host = site_host(site_key);
    result.set("site", site_key.empty() ? std::string("user") : site_key);
    result.set("site_name", site_name(site_key));
    result.set("url", post_id ? Json("https://" + host + "/questions/" + std::to_string(post_id)) : Json());
    result.set("tags", doc.get("tags", Json::array()));
    result.set("votes", doc.get("score", Json(0)));
    result.set("views", doc.get("views", Json(0)));
    result.set("answer_count", doc.get("answer_count", Json(0)));
    result.set("accepted", doc.get("accepted").truthy());
    result.set("created", created ? format_date(created) : "");
    result.set("license", doc.get("license", Json("")));
    result.set("owner", owner);
    result.set("owner_url", owner_is_number ? Json("https://" + host + "/users/" + owner) : Json());
    result.set("source", doc.get("source", Json("stackexchange")));
    result.set("relevance", std::round(score * 100) / 100);
    result.set("matched_all", matched_all);
    return result;
}
