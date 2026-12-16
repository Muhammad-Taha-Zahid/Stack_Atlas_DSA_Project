// serve.h - lets the web API (api/main.py) talk to the C++ engine.
//
// Owner: Member 3 - Muhammad Asad
//
// The website is unchanged: the React app calls the FastAPI server, and
// FastAPI starts ONE "stackatlas serve" program and keeps it running.  They talk
// through the program's standard input/output, one JSON line each way:
//
//     FastAPI -> engine:   {"command": "search", "q": "binary tree", "page": 1, "size": 10, "semantic": false}
//     engine  -> FastAPI:  {"ok": true, "result": { ...the search results... }}
//                     or:  {"ok": false, "status": 400, "error": "A document needs a title ..."}
//
// Commands: search, suggest, document, add, upload, merge, stats, explain.
#pragma once
#include <iostream>
#include <string>

#include "../engine/engine.h"

inline Json error_reply(int status, const std::string& message) {
    Json reply = Json::object();
    reply.set("ok", false);
    reply.set("status", status);
    reply.set("error", message);
    return reply;
}

// "explain": what the engine does with the words of a query (read-only; it changes nothing).
// For every word we report its word ID in the lexicon, how many documents contain it (df),
// the barrel that holds its posting list and how long that list is.  A word that is not in the
// lexicon gets word_id -1, barrel -1 and 0 postings.  We also return the best 5 results (title and
// score) and how many documents contain all words, so the page can finish its animation.
// The search runs with log = false: replaying a query must not change the autocomplete history.
// The About page animates this data.
inline Json explain_query(SearchEngine& engine, const std::string& query) {
    std::lock_guard<std::recursive_mutex> guard(engine.lock);   // same lock as stats()
    Json words = Json::array();
    for (const std::string& word : tokenize(query)) {
        int word_id = engine.lexicon.get_id(word);
        Json entry = Json::object();
        entry.set("word", word);
        entry.set("word_id", word_id);
        entry.set("df", word_id < 0 ? 0LL : engine.lexicon.df[word_id]);
        entry.set("barrel", word_id < 0 ? -1 : engine.barrels->barrel_of(word_id));
        PostingListPtr list = word_id < 0 ? nullptr : engine.postings(word_id);
        entry.set("postings", (long long)(list ? list->size() : 0));
        words.push(entry);
    }
    Json result = Json::object();
    result.set("words", words);
    result.set("num_barrels", engine.barrels->num_barrels());

    Json found = engine.search(query, 1, 5, false, false);
    Json top = Json::array();
    for (const Json& hit : found.get("results").items) {
        Json row = Json::object();
        row.set("doc_id", hit.get("doc_id"));
        row.set("title", hit.get("title"));
        row.set("score", hit.get("relevance"));
        top.push(row);
    }
    result.set("top", top);
    result.set("full_matches", found.get("full_matches"));
    return result;
}

// Run one command and return the reply.
inline Json handle_command(SearchEngine& engine, const Json& request) {
    std::string command = request.get("command").as_string();
    Json result;
    try {
        if (command == "search") {
            result = engine.search(request.get("q").as_string(), (int)request.get("page", Json(1)).as_int(),
                                   (int)request.get("size", Json(RESULTS_PER_PAGE)).as_int(),
                                   request.get("semantic").truthy(), true, request.get("all_words").truthy(),
                                   request.get("site").as_string());
        } else if (command == "suggest") {
            result = engine.suggest(request.get("q").as_string());
        } else if (command == "document") {
            result = engine.get_document(request.get("doc_id").as_int(-1));
            if (result.is_null()) return error_reply(404, "No document with this ID");
        } else if (command == "add") {
            Json documents = request.get("documents");
            std::vector<Json> items = documents.is_array() ? documents.items : std::vector<Json>{documents};
            result = Json::object();
            result.set("added", engine.add_documents(items));
        } else if (command == "upload") {
            std::vector<Json> items = parse_upload(request.get("filename").as_string(), request.get("path").as_string());
            result = Json::object();
            result.set("added", engine.add_documents(items));
        } else if (command == "merge") {
            bool started = engine.start_merge(request.get("wait").truthy());
            result = Json::object();
            result.set("started", started);
            result.set("pending", (long long)engine.delta->size());
        } else if (command == "stats") {
            result = engine.stats();
        } else if (command == "explain") {
            result = explain_query(engine, request.get("q").as_string());
        } else {
            return error_reply(400, "Unknown command: " + command);
        }
    } catch (const DocumentError& error) {
        return error_reply(400, error.what());
    }
    Json reply = Json::object();
    reply.set("ok", true);
    reply.set("result", result);
    return reply;
}

inline int serve(const std::string& index_dir) {
    std::ios::sync_with_stdio(false);
    SearchEngine engine(index_dir);
    std::cerr << "Search engine ready: " << engine.docstore->size() << " documents (loaded in "
              << engine.load_seconds << " s)\n";
    std::cout << "{\"ready\": true}" << std::endl;        // tells FastAPI we have started
    std::string line;
    while (std::getline(std::cin, line)) {
        if (strip(line).empty()) continue;
        Json reply;
        try {
            reply = handle_command(engine, Json::parse(line));
        } catch (const std::exception& error) {
            reply = error_reply(500, error.what());
        }
        std::cout << reply.dump() << std::endl;            // one line per reply; endl sends it at once
    }
    return 0;
}
