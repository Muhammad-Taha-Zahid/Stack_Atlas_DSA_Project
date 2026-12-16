// engine.h - the SearchEngine object that ties every part together.
//
// Owner: Member 3 - Muhammad Asad
//
// The web API (api/main.py) only talks to this class (through the
// "stackatlas serve" program).  On start-up it loads:
//     lexicon        word -> word ID           (fully in memory, it is small)
//     doc store      offsets + metadata arrays  (documents stay on disk)
//     barrels        only the manifest; posting lists are read on demand
//     autocomplete   tries built from the lexicon and the query log
//     semantic       GloVe vectors trimmed to our lexicon (if prepared)
//
// Thread safety: one lock (`lock`) protects the in-memory index.  A search,
// a document addition and the final swap of a merge each hold it briefly.
// The slow part of a merge (writing new barrel files) runs in a background
// thread WITHOUT the lock, so searching continues while it happens.
#pragma once
#include <chrono>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../config.h"
#include "autocomplete.h"
#include "barrels.h"
#include "delta_index.h"
#include "docstore.h"
#include "forward_index.h"
#include "json.h"
#include "lexicon.h"
#include "ranking.h"
#include "semantic.h"

class SearchEngine;
Json search_documents(SearchEngine& engine, const std::string& query, int page, int size, bool semantic,
                      bool all_words_only, const std::string& site);

// A document that cannot be added (the web API shows it as a 400 error).
struct DocumentError : std::runtime_error {
    explicit DocumentError(const std::string& message) : std::runtime_error(message) {}
};

inline double seconds_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

inline double round_to(double value, int decimals) {
    double factor = std::pow(10.0, decimals);
    return std::round(value * factor) / factor;
}

// Memory used by this program in MB (Linux only; elsewhere null).
inline Json memory_mb() {
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line))
        if (starts_with(line, "VmRSS:")) return Json(round_to(std::stod(line.substr(6)) / 1000.0, 1));  // kB -> MB
    return Json();
}

// A delta holding the documents of `first` followed by those of `second`.
inline DeltaIndex combine_deltas(const DeltaIndex& first, const DeltaIndex& second) {
    DeltaIndex combined = first;
    for (const auto& entry : second.lists) {
        auto existing = combined.lists.find(entry.first);
        if (existing == combined.lists.end()) combined.lists[entry.first] = entry.second;
        else existing->second = existing->second.concat(entry.second);
    }
    combined.doc_ids.insert(combined.doc_ids.end(), second.doc_ids.begin(), second.doc_ids.end());
    return combined;
}

class SearchEngine {
public:
    std::string index_dir;
    std::recursive_mutex lock;
    int merge_threshold;
    Lexicon lexicon;
    std::unique_ptr<DocStore> docstore;
    std::unique_ptr<BarrelReader> barrels;
    std::unique_ptr<DeltaIndex> delta;       // new documents not yet in the barrels
    std::unique_ptr<DeltaIndex> merging;     // a delta that is being merged right now (or nullptr)
    std::thread merge_thread;
    Json last_merge;                         // null until the first merge
    double avg_length = 1.0;
    std::vector<double> quality;             // metadata score of every document
    std::unique_ptr<Autocomplete> autocomplete;
    std::unique_ptr<SemanticExpander> semantic;
    double load_seconds = 0;

    explicit SearchEngine(const std::string& index_dir, int merge_threshold = DELTA_MERGE_THRESHOLD)
        : index_dir(index_dir), merge_threshold(merge_threshold) {
        auto start = std::chrono::steady_clock::now();
        lexicon = Lexicon::load(join_path(index_dir, LEXICON_FILE));
        docstore.reset(new DocStore(index_dir));
        barrels.reset(new BarrelReader(index_dir));
        delta.reset(new DeltaIndex());

        // Documents added after the last merge are in documents.jsonl but not in
        // the barrels: index them into the delta again (e.g. after a restart).
        for (long long doc_id = barrels->indexed_docs(); doc_id < (long long)docstore->size(); doc_id++) {
            uint32_t length;
            DocumentHits hits = analyze_document(docstore->get((int)doc_id), lexicon, length);
            lexicon.record_document(word_counts(hits));
            delta->add((uint32_t)doc_id, hits);
        }

        avg_length = docstore->average_length();
        for (size_t d = 0; d < docstore->size(); d++) quality.push_back(metadata_score((int)d));
        autocomplete.reset(new Autocomplete(lexicon, join_path(index_dir, QUERY_LOG_FILE),
                                            join_path(index_dir, BIGRAMS_FILE)));
        semantic.reset(new SemanticExpander(index_dir));
        load_seconds = round_to(seconds_since(start), 2);
    }

    ~SearchEngine() {
        if (merge_thread.joinable()) merge_thread.join();
    }

    // Query-independent part of the score (votes, views, answers, recency).
    double metadata_score(int doc_id) const {
        const Metadata& m = docstore->meta;
        return ::metadata_score(m.score[doc_id], m.views[doc_id], m.accepted[doc_id] != 0, m.answer_count[doc_id],
                                m.created[doc_id], docstore->oldest, docstore->newest);
    }

    // ---- posting lists from all three places ---------------------------------------
    // barrel list + list being merged + delta list (all sorted by doc ID).
    PostingListPtr postings(int word_id) {
        PostingListPtr result = barrels->get(word_id);
        for (DeltaIndex* extra : {merging.get(), delta.get()}) {
            if (!extra) continue;
            const PostingList* more = extra->get(word_id);
            if (!more) continue;
            if (!result) result = std::make_shared<PostingList>(*more);
            else result = std::make_shared<PostingList>(result->concat(*more));
        }
        return result;
    }

    // ---- search + autocomplete -------------------------------------------------------
    Json search(const std::string& query, int page = 1, int size = RESULTS_PER_PAGE, bool semantic_mode = false,
                bool log = true, bool all_words_only = false,
                const std::string& site = "") {
        page = std::max(1, page);
        size = std::min(std::max(1, size), MAX_RESULTS_PER_PAGE);
        std::lock_guard<std::recursive_mutex> guard(lock);
        Json response = search_documents(*this, query, page, size, semantic_mode, all_words_only, site);
        if (log && page == 1 && response.get("total").as_int() > 0)
            autocomplete->record_query(response.get("used_query").as_string());
        return response;
    }

    Json suggest(const std::string& text) {
        auto start = std::chrono::steady_clock::now();
        std::vector<Suggestion> suggestions;
        {
            std::lock_guard<std::recursive_mutex> guard(lock);
            suggestions = autocomplete->suggest(text);
        }
        Json list = Json::array();
        for (const Suggestion& s : suggestions) {
            Json item = Json::object();
            item.set("text", s.text);
            item.set("source", s.source);
            list.push(item);
        }
        Json response = Json::object();
        response.set("prefix", text);
        response.set("suggestions", list);
        response.set("took_ms", round_to(seconds_since(start) * 1000, 3));
        return response;
    }

    // The full document, or null if there is no such doc ID.
    Json get_document(long long doc_id) {
        std::lock_guard<std::recursive_mutex> guard(lock);
        if (doc_id < 0 || doc_id >= (long long)docstore->size()) return Json();
        Json doc = docstore->get((int)doc_id);
        std::string key = doc.get("site").as_string();
        int index = site_index(key);
        doc.set("site_name", index == SITE_USER ? std::string("Added by you") : std::string(SITES[index].name));
        long long post_id = doc.get("post_id").as_int();
        std::string host = index == SITE_USER ? SITE_URL.substr(SITE_URL.find("//") + 2) : std::string(SITES[index].host);
        doc.set("url", post_id ? Json("https://" + host + "/questions/" + std::to_string(post_id)) : Json());
        return doc;
    }

    // ---- adding documents -----------------------------------------------------------
    // Validate, index (into the delta) and store one new document.
    Json add_document(const Json& raw);      // body in new_documents.h (it needs clean_document)

    Json add_documents(const std::vector<Json>& raws) {
        Json added = Json::array();
        for (const Json& raw : raws) added.push(add_document(raw));
        return added;
    }

    // ---- merging the delta into the barrels ---------------------------------------
    // Merge new documents into the barrels.  Returns false if there is nothing to do.
    bool start_merge(bool wait = false) {
        std::vector<std::string> words;
        std::vector<long long> df, cf;
        long long indexed_docs;
        {
            std::lock_guard<std::recursive_mutex> guard(lock);
            if (merging || delta->size() == 0) return false;
            merging = std::move(delta);              // the old delta is now "being merged"
            delta.reset(new DeltaIndex());           // new documents go into a fresh delta
            words = lexicon.words;                   // a snapshot of the lexicon
            df = lexicon.df;
            cf = lexicon.cf;
            indexed_docs = (long long)docstore->size();
        }
        if (merge_thread.joinable()) merge_thread.join();   // the previous merge has finished already
        merge_thread = std::thread(&SearchEngine::merge, this, words, df, cf, indexed_docs);
        if (wait) merge_thread.join();
        return true;
    }

    // ---- statistics for the About page ---------------------------------------------
    Json stats() {
        std::lock_guard<std::recursive_mutex> guard(lock);
        std::string stats_path = join_path(index_dir, "build_stats.json");
        Json build = Json::object();
        if (file_exists(stats_path)) {
            try { build = Json::parse(read_whole_file(stats_path)); } catch (...) {}
        }
        Json cache = Json::object();
        cache.set("size", (long long)barrels->postings_cache->size());
        cache.set("hits", barrels->postings_cache->hits);
        cache.set("misses", barrels->postings_cache->misses);

        Json s = Json::object();
        s.set("documents", (long long)docstore->size());
        s.set("vocabulary", (long long)lexicon.size());
        s.set("barrels", barrels->num_barrels());
        s.set("barrels_disk_mb", round_to(barrels->disk_size() / 1e6, 1));
        s.set("indexed_in_barrels", barrels->indexed_docs());
        s.set("pending_in_memory", (long long)(delta->size() + (merging ? merging->size() : 0)));
        s.set("merging_now", merging != nullptr);
        s.set("last_merge", last_merge);
        s.set("postings_cache", cache);
        s.set("barrel_reads", barrels->barrel_reads);
        s.set("autocomplete_words", (long long)autocomplete->word_trie.size);
        s.set("logged_queries", (long long)autocomplete->query_counts.size());
        s.set("semantic_available", semantic->available);
        s.set("semantic_words", (long long)semantic->words.size());
        s.set("average_document_words", round_to(avg_length, 1));
        s.set("load_seconds", load_seconds);
        s.set("memory_mb", memory_mb());
        s.set("build", build);
        long long per_site[NUM_SITES + 1] = {0};
        for (uint8_t site : docstore->meta.site) per_site[site == SITE_USER ? NUM_SITES : site]++;
        Json sites = Json::array();
        for (int i = 0; i <= NUM_SITES; i++) {
            if (per_site[i] == 0) continue;
            Json entry = Json::object();
            entry.set("key", i == NUM_SITES ? std::string("user") : std::string(SITES[i].key));
            entry.set("name", i == NUM_SITES ? std::string("Added by you") : std::string(SITES[i].name));
            entry.set("documents", per_site[i]);
            sites.push(entry);
        }
        s.set("sites", sites);
        return s;
    }

private:
    // Runs in the background thread.
    void merge(std::vector<std::string> words, std::vector<long long> df, std::vector<long long> cf,
               long long indexed_docs) {
        auto start = std::chrono::steady_clock::now();
        std::string lexicon_path = join_path(index_dir, LEXICON_FILE);
        try {
            // Slow part, no lock: write the new barrel files and lexicon beside the old ones.
            MergePlan plan = prepare_merge(*barrels, merging->lists, (long long)words.size(), indexed_docs);
            Lexicon::write_file(lexicon_path + ".tmp", words, df, cf);
            plan.files_to_swap.push_back({lexicon_path + ".tmp", lexicon_path});
            // Fast part, with the lock: swap the files in.
            long long merged;
            {
                std::lock_guard<std::recursive_mutex> guard(lock);
                commit_merge(*barrels, plan.files_to_swap, plan.new_manifest);
                merged = (long long)merging->size();
                merging.reset();
            }
            Json rewritten = Json::array();
            for (int b : plan.rewritten_barrels) rewritten.push(Json(b));
            std::time_t now = std::time(nullptr);
            char clock[16];
            std::strftime(clock, sizeof clock, "%H:%M:%S", std::localtime(&now));
            Json info = Json::object();
            info.set("documents", merged);
            info.set("barrels_rewritten", rewritten);
            info.set("seconds", round_to(seconds_since(start), 2));
            info.set("at", std::string(clock));
            std::lock_guard<std::recursive_mutex> guard(lock);
            last_merge = info;
        } catch (const std::exception& error) {      // keep serving even if a merge fails
            std::lock_guard<std::recursive_mutex> guard(lock);
            // put the documents back so they stay searchable and are merged next time
            delta.reset(new DeltaIndex(combine_deltas(*merging, *delta)));
            merging.reset();
            last_merge = Json::object();
            last_merge.set("error", std::string(error.what()));
        }
    }
};

#include "new_documents.h"
#include "search.h"
