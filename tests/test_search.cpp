// test_search.cpp - end-to-end behaviour of the search engine on the mini index.
//
// Build and run: ./build.sh  then  ./test_search   (see test_helpers.h)
#include "test_helpers.h"

// ---------------------------------------------------------------------------
// End-to-end searches
// ---------------------------------------------------------------------------
void test_searches(const std::string& dir) {
    SearchEngine engine(dir);
    Json response = engine.search("rebase");
    CHECK(titles(response) == std::vector<std::string>({"Git merge vs rebase for feature branches"}));
    CHECK(ends_with(response.get("results").items[0].get("url").as_string(), "/questions/6"));

    response = engine.search("data structures and algorithms");
    CHECK(titles(response)[0] == "Building an inverted index for a search engine");
    CHECK(response.get("results").items[0].get("matched_all").truthy() && response.get("full_matches").as_int() == 1);
    for (size_t i = 1; i < response.get("results").size(); i++)
        CHECK(!response.get("results").items[i].get("matched_all").truthy());   // partial matches come after

    // every matching document is shown (full matches first, then partial ones) ...
    CHECK(response.get("full_matches").as_int() + response.get("partial_matches").as_int() == response.get("total").as_int());
    CHECK(response.get("total").as_int() > response.get("full_matches").as_int());
    CHECK(response.get("highlight").size() >= 4);                // the words the page highlights
    // ... unless "all words only" is on
    Json strict = engine.search("data structures and algorithms", 1, 50, false, false, true);
    CHECK(strict.get("total").as_int() == 1 && strict.get("partial_matches").as_int() == 0);

    CHECK(starts_with(titles(engine.search("tree"))[0], "Binary search tree"));  // title beats body
    CHECK(titles(engine.search("c++"))[0] == "Speeding up C++ template compilation");
    CHECK(titles(engine.search("c#"))[0] == "Dependency injection patterns in C#");
    CHECK(titles(engine.search("node.js"))[0] == "Structuring a Node.js REST API into layers");

    response = engine.search("algoritms");                       // spelling correction
    CHECK(response.get("corrected").truthy() && response.get("used_query").as_string() == "algorithms");
    CHECK(response.get("total").as_int() == 3);
    response = engine.search("qwxzv");
    CHECK(response.get("total").as_int() == 0 && response.get("results").size() == 0);

    std::vector<std::string> everything = titles(engine.search("the", 1, 50));
    std::vector<std::string> pages = titles(engine.search("the", 1, 2));
    for (const std::string& t : titles(engine.search("the", 2, 2))) pages.push_back(t);
    CHECK(pages == std::vector<std::string>(everything.begin(), everything.begin() + 4));

    bool highlighted = false;                                    // snippet highlights the query
    for (const Json& piece : engine.search("ordered traversal").get("results").items[0].get("snippet").items)
        if (piece.get("hit").truthy() && to_lower(piece.get("text").as_string()).find("ordered traversal") != std::string::npos)
            highlighted = true;
    CHECK(highlighted);

    engine.search("git rebase");                                 // autocomplete learns from the query log
    Json suggestions = engine.suggest("git re");
    CHECK(suggestions.get("suggestions").items[0].get("text").as_string() == "git rebase");
    CHECK(suggestions.get("took_ms").as_double() < 100);
    for (const char* text : {"d", "da", "c", "t", "re", "git"}) CHECK(engine.suggest(text).get("suggestions").size() <= 5);
    for (const char* text : {"d", "c", "t", "re"}) CHECK(engine.suggest(text).get("suggestions").size() >= 3);
}

void test_adding_documents(const std::string& dir) {
    Json doc = Json::object();
    doc.set("title", "Quantum flux capacitor design");
    doc.set("body", "How do I design a flux capacitor?");
    long long doc_id;
    {
        SearchEngine engine(dir, 1000);
        Json result = engine.add_document(doc);
        doc_id = result.get("doc_id").as_int();
        CHECK(result.get("new_words").as_int() >= 3);
        CHECK(engine.search("flux capacitor").get("results").items[0].get("doc_id").as_int() == doc_id);

        bool rejected = false;                                   // bad documents are rejected
        Json empty = Json::object();
        empty.set("title", "");
        empty.set("body", "   ");
        try { engine.add_document(empty); } catch (const DocumentError&) { rejected = true; }
        CHECK(rejected);

        Json quokka = Json::parse(R"({"Title": "Quokka caching strategy", "Body": "<p>Quokka cache</p>",
            "Tags": "|caching|performance|", "Score": 250, "ViewCount": 90000, "CreationDate": "2015-01-01T00:00:00",
            "AcceptedAnswerId": "9", "answers": [{"Body": "<p>Use LRU.</p>"}]})");
        long long q = engine.add_document(quokka).get("doc_id").as_int();
        Json stored = engine.get_document(q);
        CHECK(stored.get("score").as_int() == 250 && stored.get("accepted").truthy());
        CHECK(stored.get("answers").items[0].as_string() == "Use LRU.");
        CHECK(stored.get("tags").items[0].as_string() == "caching");
        Json plain = Json::object();
        plain.set("title", "quokka");
        long long p = engine.add_document(plain).get("doc_id").as_int();
        CHECK(engine.quality[q] > engine.quality[p]);            // votes and views count for new documents too
    }
    // restart before merging: the document is re-indexed from documents.jsonl
    SearchEngine restarted(dir);
    CHECK(restarted.search("flux capacitor").get("results").items[0].get("doc_id").as_int() == doc_id);
    std::vector<std::vector<std::string>> before;
    for (const char* q : {"flux", "design", "git", "tree", "quokka"}) before.push_back(titles(restarted.search(q, 1, 10, false, false)));
    CHECK(restarted.start_merge(true));
    CHECK(restarted.last_merge.is_object() && !restarted.last_merge.has("error"));
    CHECK(restarted.delta->size() == 0 && restarted.barrels->indexed_docs() == 11);
    std::vector<std::vector<std::string>> after;
    for (const char* q : {"flux", "design", "git", "tree", "quokka"}) after.push_back(titles(restarted.search(q, 1, 10, false, false)));
    CHECK(before == after);                                      // same answers after the merge
}

void test_uploads(const std::string& dir) {
    std::string path = join_path(dir, "upload.tmp");
    write_whole_file(path, R"([{"title": "One"}, {"title": "Two"}])");
    CHECK(parse_upload("a.json", path).size() == 2);
    write_whole_file(path, "My title\nfirst line\nsecond line");
    std::vector<Json> docs = parse_upload("a.txt", path);
    CHECK(docs.size() == 1 && docs[0].get("title").as_string() == "My title" &&
          docs[0].get("body").as_string() == "first line\nsecond line");
    bool rejected = false;
    try { parse_upload("notes.pdf", path); } catch (const DocumentError&) { rejected = true; }
    CHECK(rejected);
    write_whole_file(path, R"(<?xml version="1.0" encoding="utf-8"?><posts>
        <row Id="900" PostTypeId="1" Title="Wombat deployment" Body="&lt;p&gt;Deploying wombats&lt;/p&gt;" Tags="|devops|" Score="5" />
        <row Id="901" PostTypeId="2" ParentId="900" Body="&lt;p&gt;Use containers&lt;/p&gt;" /></posts>)");
    docs = parse_upload("new_posts.xml", path);
    CHECK(docs.size() == 1);
    SearchEngine engine(dir, 1000);
    long long id = engine.add_documents(docs).items[0].get("doc_id").as_int();
    CHECK(engine.get_document(id).get("answers").items[0].as_string() == "Use containers");
    CHECK(engine.search("wombat containers").get("results").items[0].get("doc_id").as_int() == id);
}

void test_semantic_search(const std::string& dir) {
    // A tiny fake GloVe file: "rebase" and "rewrites" point the same way.
    std::vector<std::string> words = {"rebase", "history", "rewrites", "tree"};
    std::vector<std::vector<float>> rows = {{1, 0, 0}, {0.9f, 0.1f, 0}, {0.95f, 0, 0.05f}, {0, 1, 0}};
    std::vector<float> vectors;
    for (auto& row : rows) {
        float length = std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
        for (float x : row) vectors.push_back(x / length);
    }
    save_npy(join_path(dir, GLOVE_VECTORS_FILE), vectors, 4, 3);
    write_whole_file(join_path(dir, GLOVE_VOCAB_FILE), "rebase\nhistory\nrewrites\ntree\n");
    int old = SEMANTIC_MIN_DF;
    SEMANTIC_MIN_DF = 1;
    SearchEngine engine(dir);
    Json response = engine.search("rewrites", 1, 10, true);
    std::set<std::string> expanded;
    for (const Json& pair : response.get("expansions").get("rewrites").items) expanded.insert(pair.items[0].as_string());
    CHECK(expanded.count("rebase") && !expanded.count("tree"));
    CHECK(response.get("total").as_int() >= 1);
    SEMANTIC_MIN_DF = old;
}

// Two "sites" built from the fixture: the site filter, the site counts, the links and the per-site limit.
void test_sites() {
    std::string root = (fs::temp_directory_path() / "stackatlas_test_sites_dump").string();
    fs::remove_all(root);
    for (const char* key : {"cs", "cooking"}) {
        fs::create_directories(join_path(root, key));
        fs::copy_file(FIXTURE, join_path(join_path(root, key), "Posts.xml"));
    }
    std::string dir = (fs::temp_directory_path() / "stackatlas_test_sites").string();
    fs::remove_all(dir);
    std::streambuf* old = std::cout.rdbuf(nullptr);
    build_index(root, dir, 4);
    std::cout.rdbuf(old);

    SearchEngine engine(dir);
    Json both = engine.search("rebase", 1, 10, false, false);
    CHECK(both.get("total").as_int() == 2);
    CHECK(both.get("sites").size() == 2);
    Json only_cs = engine.search("rebase", 1, 10, false, false, false, "cs");
    CHECK(only_cs.get("total").as_int() == 1 && only_cs.get("results").size() == 1);
    CHECK(only_cs.get("results").items[0].get("site").as_string() == "cs");
    CHECK(starts_with(only_cs.get("results").items[0].get("url").as_string(), "https://cs.stackexchange.com/questions/"));
    CHECK(only_cs.get("sites").size() == 2);                      // counts are of ALL sites, not only the chosen one
    Json cooking = engine.search("rebase", 1, 10, false, false, false, "cooking");
    CHECK(starts_with(cooking.get("results").items[0].get("url").as_string(), "https://cooking.stackexchange.com/"));
    CHECK(engine.search("rebase", 1, 10, false, false, false, "law").get("total").as_int() == 0);
    CHECK(engine.get_document(0).get("site_name").as_string() == "Computer Science");
    CHECK(engine.stats().get("sites").size() == 2);

    // per-site limit: each site keeps at most 2 threads
    fs::remove_all(dir);
    old = std::cout.rdbuf(nullptr);
    build_index(root, dir, 4, 2);
    std::cout.rdbuf(old);
    SearchEngine limited(dir);
    CHECK(limited.stats().get("documents").as_int() <= 4);
    for (const Json& site : limited.stats().get("sites").items) CHECK(site.get("documents").as_int() <= 2);
}

int main() {
    test_searches(fresh_index("search"));
    test_adding_documents(fresh_index("add"));
    test_uploads(fresh_index("upload"));
    test_semantic_search(fresh_index("semantic"));
    test_sites();
    return finish_tests("search");
}
