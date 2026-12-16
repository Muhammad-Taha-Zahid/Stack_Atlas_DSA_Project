// stackatlas.cpp - the main program.  Every tool of the search engine is one command:
//
//     stackatlas build <data/dump> [--per-site 10000]   build the whole index of the ten sites
//     stackatlas build <Posts.xml> --site cs            ... or of one Posts.xml
//     stackatlas prepare-glove <glove.6B.100d.txt>      trim GloVe vectors to our words
//     stackatlas search "binary search tree" [--semantic] [--page 2]
//     stackatlas suggest "unit te"                      autocomplete suggestions
//     stackatlas inspect word python | doc 42 | barrels
//     stackatlas benchmark [--with-add]
//     stackatlas serve                                  used by the web API (api/main.py)
//
// Every command also takes  --index-dir <folder>  (default: index, or the
// SE_INDEX_DIR environment variable).
//
// Build it (from the project folder):
//     g++ -std=c++17 -O2 -pthread programs/stackatlas.cpp -o stackatlas -lz
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "../engine/engine.h"
#include "benchmark.h"
#include "build_index.h"
#include "inspect_index.h"
#include "prepare_glove.h"
#include "serve.h"

const char* USAGE =
    "Usage:\n"
    "  stackatlas build <data/dump | Posts.xml> [--per-site 10000] [--site cs] [--barrels 64]\n"
    "  stackatlas prepare-glove <glove.6B.100d.txt>\n"
    "  stackatlas search \"query words\" [--semantic] [--page N]\n"
    "  stackatlas suggest \"what the user typed\"\n"
    "  stackatlas inspect word <word> | doc <doc id> | barrels\n"
    "  stackatlas benchmark [--with-add]\n"
    "  stackatlas serve\n"
    "Every command also takes --index-dir <folder> (default: index)\n";

// Print one search response in a readable way (for the terminal / viva).
void print_results(const Json& response) {
    std::cout << response.get("total").as_int() << " results (" << response.get("full_matches").as_int()
              << " contain every word) in " << response.get("took_ms").as_double() << " ms\n";
    if (response.get("corrected").truthy())
        std::cout << "Showing results for: " << response.get("used_query").as_string() << "\n";
    for (const auto& expansion : response.get("expansions").fields) {
        std::cout << "  " << expansion.first << " also matches:";
        for (const Json& pair : expansion.second.items)
            std::cout << " " << pair.items[0].as_string() << " (" << pair.items[1].as_double() << ")";
        std::cout << "\n";
    }
    int rank = 1 + (int)((response.get("page").as_int() - 1) * response.get("size").as_int());
    for (const Json& r : response.get("results").items) {
        std::cout << "\n" << rank++ << ". " << r.get("title").as_string() << "   [" << r.get("site_name").as_string() << ", score " << r.get("relevance").as_double()
                  << (r.get("matched_all").truthy() ? "" : ", partial match") << "]\n";
        std::cout << "   doc " << r.get("doc_id").as_int() << ", " << r.get("votes").as_int() << " votes, "
                  << r.get("views").as_int() << " views, " << r.get("created").as_string() << "\n   ";
        for (const Json& piece : r.get("snippet").items) {
            std::string text = piece.get("text").as_string();
            std::cout << (piece.get("hit").truthy() ? "[" + text + "]" : text);   // [hits] in brackets
        }
        std::cout << "\n";
    }
}

int main(int argc, char** argv) {
    // Read the arguments: words, and "--name value" options.
    std::vector<std::string> words;
    std::string index_dir = std::getenv("SE_INDEX_DIR") ? std::getenv("SE_INDEX_DIR") : "index";
    int barrels = NUM_BARRELS, page = 1, per_site = PER_SITE_LIMIT;
    std::string site = "softwareengineering";
    bool semantic = false, with_add = false;
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--index-dir" && i + 1 < argc) index_dir = argv[++i];
        else if (arg == "--barrels" && i + 1 < argc) barrels = std::atoi(argv[++i]);
        else if (arg == "--page" && i + 1 < argc) page = std::atoi(argv[++i]);
        else if (arg == "--per-site" && i + 1 < argc) per_site = std::atoi(argv[++i]);
        else if (arg == "--site" && i + 1 < argc) site = argv[++i];
        else if (arg == "--semantic") semantic = true;
        else if (arg == "--with-add") with_add = true;
        else words.push_back(arg);
    }
    if (words.empty()) {
        std::cout << USAGE;
        return 1;
    }
    std::string command = words[0];
    try {
        if (command == "build" && words.size() >= 2) return build_index(words[1], index_dir, barrels, per_site, site);
        if (command == "prepare-glove" && words.size() >= 2) return prepare_glove(words[1], index_dir);
        if (command == "serve") return serve(index_dir);
        if (command == "benchmark") return benchmark(index_dir, with_add);
        if (command == "inspect" && words.size() >= 3 && words[1] == "word") { show_word(index_dir, words[2]); return 0; }
        if (command == "inspect" && words.size() >= 3 && words[1] == "doc") { show_doc(index_dir, std::stoul(words[2])); return 0; }
        if (command == "inspect" && words.size() >= 2 && words[1] == "barrels") { show_barrels(index_dir); return 0; }
        if (command == "search" && words.size() >= 2) {
            SearchEngine engine(index_dir);
            print_results(engine.search(words[1], page, RESULTS_PER_PAGE, semantic, false));
            return 0;
        }
        if (command == "suggest" && words.size() >= 2) {
            SearchEngine engine(index_dir);
            Json response = engine.suggest(words[1]);
            for (const Json& s : response.get("suggestions").items)
                std::cout << s.get("text").as_string() << "   (" << s.get("source").as_string() << ")\n";
            std::cout << "in " << response.get("took_ms").as_double() << " ms\n";
            return 0;
        }
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
    std::cout << USAGE;
    return 1;
}
