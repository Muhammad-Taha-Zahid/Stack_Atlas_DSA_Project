// test_helpers.h - what every test program needs: the CHECK macro and a small index.
//
// Each test_*.cpp file is its own small program.  Build and run them all with
//     ./build.sh          (or build.bat on Windows)
// They build a small index from tests/fixtures/mini_posts.xml and check
// every part of the engine.
#pragma once
#include <algorithm>
#include <iostream>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../engine/engine.h"
#include "../programs/build_index.h"

inline int failures = 0, checks = 0;

// CHECK(something that must be true)
#define CHECK(condition)                                                                    \
    do {                                                                                    \
        checks++;                                                                           \
        if (!(condition)) {                                                                 \
            failures++;                                                                     \
            std::cout << "  FAILED line " << __LINE__ << ": " #condition << "\n";          \
        }                                                                                   \
    } while (0)

const std::string FIXTURE = "tests/fixtures/mini_posts.xml";

// A freshly built mini index in a temporary folder.
inline std::string fresh_index(const std::string& name) {
    std::string dir = (fs::temp_directory_path() / ("stackatlas_test_" + name)).string();
    fs::remove_all(dir);
    std::streambuf* old = std::cout.rdbuf(nullptr);          // hide the build messages
    build_index(FIXTURE, dir, 4);
    std::cout.rdbuf(old);
    return dir;
}

inline std::vector<std::string> titles(const Json& response) {
    std::vector<std::string> list;
    for (const Json& r : response.get("results").items) list.push_back(r.get("title").as_string());
    return list;
}

inline DocList random_sorted(std::mt19937& random, int n, int high) {
    std::set<uint32_t> values;
    while ((int)values.size() < n) values.insert(random() % high);
    return DocList(values.begin(), values.end());
}

// Print the summary; the program's exit code tells GitHub Actions if anything failed.
inline int finish_tests(const char* name) {
    std::cout << name << ": " << checks - failures << " of " << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
