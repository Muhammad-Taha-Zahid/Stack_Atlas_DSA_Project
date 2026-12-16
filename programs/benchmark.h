// benchmark.h - measures search speed, autocomplete speed and memory.
//
// Owner: Member 2 - Muhammad Saad Murtaza
//
// Usage:
//     stackatlas benchmark                # uses index/
//     stackatlas benchmark --with-add     # also time adding one document (it STAYS in the index)
//
// Every query is run twice: the first run reads the barrels from disk
// ("cold"), the second one is answered from the LRU cache ("warm").
#pragma once
#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../engine/engine.h"

inline double time_ms(const std::function<void()>& work) {
    auto start = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

inline void report(const std::string& name, std::vector<double> times) {
    std::sort(times.begin(), times.end());
    double sum = 0;
    for (double t : times) sum += t;
    double p95 = times[std::min(times.size() - 1, (size_t)(0.95 * times.size()))];
    printf("  %-28s avg %7.1f ms   p95 %7.1f ms   max %7.1f ms\n", name.c_str(), sum / times.size(), p95, times.back());
}

inline int benchmark(const std::string& index_dir, bool with_add) {
    const std::vector<std::string> SINGLE = {"python", "java", "database", "testing", "architecture", "git", "algorithm",
                                             "microservices", "refactoring", "agile", "the", "inheritance", "exception"};
    const std::vector<std::string> MULTI = {"unit testing private methods", "git merge vs rebase", "binary search tree",
                                            "dependency injection in c#", "how to design a rest api",
                                            "data structures and algorithms", "should i use microservices or a monolith",
                                            "code review best practices for a small team",
                                            "the difference between a class and an object"};
    // Queries of 1 to 5 words: the project says longer queries must not be much slower.
    const std::map<int, std::vector<std::string>> BY_LENGTH = {
        {1, {"testing", "design", "database", "agile", "performance"}},
        {2, {"unit testing", "design patterns", "database design", "agile scrum", "code review"}},
        {3, {"unit testing framework", "design patterns java", "relational database design", "agile scrum team",
             "code review process"}},
        {4, {"unit testing private methods", "design patterns in java", "how to design databases",
             "agile scrum for teams", "code review best practices"}},
        {5, {"how to unit test private methods", "best design patterns for java", "how to design a relational database",
             "is agile scrum good for teams", "code review best practices for teams"}},
    };
    const std::vector<std::string> PREFIXES = {"py", "jav", "dat", "te", "arch", "micro", "ref", "a", "binary se", "how to d"};

    SearchEngine* engine_pointer = nullptr;
    double load_ms = time_ms([&]() { engine_pointer = new SearchEngine(index_dir); });
    std::unique_ptr<SearchEngine> engine(engine_pointer);
    printf("Loaded %zu documents, %zu words in %.1f s, memory %s MB\n\n", engine->docstore->size(),
           engine->lexicon.size(), load_ms / 1000, memory_mb().dump().c_str());

    struct Run { std::string label; std::vector<std::string> queries; bool semantic; };
    std::vector<std::string> semantic_queries(SINGLE.begin(), SINGLE.begin() + 6);
    semantic_queries.insert(semantic_queries.end(), MULTI.begin(), MULTI.begin() + 4);
    for (const Run& run : std::vector<Run>{{"single word", SINGLE, false}, {"multi word", MULTI, false},
                                           {"semantic", semantic_queries, true}}) {
        engine->barrels->reload();                    // empty caches -> cold
        std::vector<double> cold, warm;
        for (const std::string& q : run.queries) cold.push_back(time_ms([&]() { engine->search(q, 1, 10, run.semantic, false); }));
        for (const std::string& q : run.queries) warm.push_back(time_ms([&]() { engine->search(q, 1, 10, run.semantic, false); }));
        report(run.label + " (cold)", cold);
        report(run.label + " (warm)", warm);
    }

    std::vector<double> autocomplete_times;
    for (int round = 0; round < 20; round++)
        for (const std::string& p : PREFIXES) autocomplete_times.push_back(time_ms([&]() { engine->suggest(p); }));
    report("autocomplete", autocomplete_times);

    printf("\nBy query length (cold cache, then warm):  target < 500 ms (1 word), < 1500 ms (5 words)\n");
    for (const auto& entry : BY_LENGTH) {
        engine->barrels->reload();
        std::vector<double> times;
        for (int pass = 0; pass < 2; pass++)
            for (const std::string& q : entry.second) times.push_back(time_ms([&]() { engine->search(q, 1, 10, false, false); }));
        double sum = 0, worst = 0;
        for (double t : times) { sum += t; worst = std::max(worst, t); }
        double target = entry.first == 1 ? 500 : 1500;
        printf("  %d word(s): avg %7.1f ms   worst %7.1f ms   %s\n", entry.first, sum / times.size(), worst,
               worst < target ? "OK" : "TOO SLOW");
    }

    if (with_add) {
        Json doc = Json::object();
        doc.set("title", "Benchmark document about caching");
        doc.set("body", "Testing how fast a new document is indexed.");
        printf("  %-28s %7.1f ms\n", "add one document", time_ms([&]() { engine->add_document(doc); }));
    }
    printf("\nMemory after benchmark: %s MB\n", memory_mb().dump().c_str());
    return 0;
}
