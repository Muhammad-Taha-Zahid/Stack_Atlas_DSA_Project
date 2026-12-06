// main.cpp - command line entry point of build_index.
//
// Usage:
//   build_index --docs data/sample/docs.tsv --out index     build lexicon, forward and inverted index
//   build_index --out index --lookup quicksort                print the posting list of one word
//   build_index --out index --query "binary search tree"      load only the barrels of these words
//   build_index --out index --search "binary search tree"     rank matching documents and show metadata
#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "barrel_loader.hpp"
#include "barrels.hpp"
#include "build_inverted.hpp"
#include "doc_store.hpp"
#include "forward_index.hpp"
#include "hits.hpp"
#include "lexicon.hpp"
#include "lookup_word.hpp"
#include "search.hpp"
#include "tokenizer.hpp"

namespace {
using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// reads "--key value" pairs and standalone "--and" flag into a map
std::map<std::string, std::string> parseArgs(int argc, char** argv) {
    std::map<std::string, std::string> args;
    for (int i = 1; i < argc; ++i) {
        std::string key = argv[i];
        if (key == "--and") {
            args[key] = "1";
        } else if (i + 1 < argc) {
            args[key] = argv[++i];
        }
    }
    return args;
}

int usage() {
    std::cerr << "usage:\n"
                 "  build_index --docs <docs.tsv> --out <index_dir>\n"
                 "  build_index --out <index_dir> --lookup <word>\n"
                 "  build_index --out <index_dir> --query \"<words>\"\n"
                 "  build_index --out <index_dir> --search \"<words>\" [--top <k>] [--and]\n";
    return 1;
}

int buildAll(const std::string& docsPath, const std::string& outDir) {
    std::filesystem::create_directories(outDir);

    // PASS 1: lexicon
    Clock::time_point start = Clock::now();
    Lexicon lexicon = buildLexicon(docsPath);
    std::cout << "pass 1 lexicon:  " << lexicon.size() << " words, "
              << secondsSince(start) << " s\n";

    // PASS 2: forward index + document metadata store
    start = Clock::now();
    std::uint32_t docs = buildForwardIndex(docsPath, lexicon, outDir);
    buildDocStore(docsPath, outDir);
    std::cout << "pass 2 forward:  " << docs << " documents, "
              << secondsSince(start) << " s\n";

    // PASS 3: inverted index in balanced barrels, built from the forward barrels
    start = Clock::now();
    ForwardIndex forward(outDir, lexicon.size());
    BarrelMap barrelMap = BarrelMap::balanced(lexicon, kNumBarrels);
    std::uint32_t words = buildInvertedIndex(forward, lexicon, barrelMap, outDir);
    barrelMap.save(outDir + "/barrels.txt");
    std::cout << "pass 3 inverted: " << words << " posting lists in "
              << barrelMap.numBarrels() << " barrels, " << secondsSince(start) << " s\n";

    // lexicon.txt now has barrelID and the offsets of both tiers for every word
    lexicon.save(outDir + "/lexicon.txt");
    std::cout << "done, index written to " << outDir << "\n";
    return 0;
}

int lookup(const std::string& outDir, const std::string& rawWord) {
    std::vector<std::string> tokens = tokenize(rawWord);
    if (tokens.empty()) {
        std::cout << "\"" << rawWord << "\" is not a searchable word\n";
        return 0;
    }
    const std::string& word = tokens[0];

    Lexicon lexicon;
    lexicon.load(outDir + "/lexicon.txt");
    std::uint32_t wordID = lexicon.find(word);
    if (wordID == Lexicon::kNotFound) {
        std::cout << "\"" << word << "\" is not in the lexicon\n";
        return 0;
    }

    PostingList postings = findPostings(lexicon, outDir, word);
    if (postings.empty()) {
        std::cout << "\"" << word << "\" has no postings\n";
        return 0;
    }

    std::cout << "\"" << word << "\" (wordID " << wordID << ", barrel "
              << lexicon.info(wordID).barrelID << ") is in "
              << postings.size() << " documents:\n";
    for (const Posting& posting : postings) {
        std::cout << "  doc " << posting.docID << ":";
        for (Hit hit : posting.hits)
            std::cout << " (" << fieldName(hitField(hit)) << "," << hitPosition(hit) << ")";
        std::cout << "\n";
    }
    return 0;
}

// loads only the barrels the query words need and prints what that cost
int query(const std::string& outDir, const std::string& rawQuery) {
    std::vector<std::string> words = tokenize(rawQuery);
    if (words.empty()) {
        std::cout << "\"" << rawQuery << "\" has no searchable words\n";
        return 0;
    }

    Lexicon lexicon;
    lexicon.load(outDir + "/lexicon.txt");

    BarrelLoader loader(lexicon, outDir);
    QueryLists result = loader.load(words);
    if (result.words.empty()) {
        std::cout << "none of the words are in the lexicon\n";
        return 0;
    }

    for (std::size_t i = 0; i < result.words.size(); ++i) {
        std::cout << "  " << result.words[i] << ": " << result.lists[i].size() << " documents\n";
    }
    std::cout << "tier used: " << (result.tier == Tier::Short ? "short" : "full") << ", "
              << result.commonDocs << " documents contain all the words\n";
    loader.printStats(std::cout);
    return 0;
}

int search(const std::string& outDir, const std::string& rawQuery,
           std::size_t topK, bool requireAll) {
    Clock::time_point start = Clock::now();

    Lexicon lexicon;
    lexicon.load(outDir + "/lexicon.txt");

    SearchEngine engine(lexicon, outDir);
    SearchResponse response = engine.search(rawQuery, topK, requireAll);

    if (response.queryWords.empty() || response.results.empty()) {
        std::cout << "no matching documents found for \"" << rawQuery << "\"\n";
        return 0;
    }

    std::cout << "found " << response.totalCandidates << " candidate documents in "
              << std::fixed << std::setprecision(4) << secondsSince(start) << " s"
              << " (tier: " << (response.tierUsed == Tier::Short ? "short" : "full") << ")\n";

    for (std::size_t i = 0; i < response.results.size(); ++i) {
        const SearchResult& res = response.results[i];
        std::cout << "\n" << (i + 1) << ". [doc " << res.docID << "] "
                  << (res.title.empty() ? "(untitled)" : res.title)
                  << "  (score: " << std::fixed << std::setprecision(2) << res.score
                  << ", matched: " << res.matchedTerms << "/" << response.queryWords.size() << ")\n";
        if (!res.tags.empty()) {
            std::cout << "   tags: " << res.tags << "\n";
        }
        if (!res.snippet.empty()) {
            std::cout << "   " << res.snippet << "\n";
        }
    }

    std::cout << "\nbarrels opened: " << response.loadStats.barrelsOpened() << " ("
              << response.loadStats.shortBarrelsOpened << " short, "
              << response.loadStats.fullBarrelsOpened << " full), "
              << "bytes read: " << response.loadStats.bytesRead() << "\n";
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    std::map<std::string, std::string> args = parseArgs(argc, argv);
    if (!args.count("--out")) return usage();
    try {
        if (args.count("--lookup")) return lookup(args["--out"], args["--lookup"]);
        if (args.count("--query")) return query(args["--out"], args["--query"]);
        if (args.count("--search")) {
            std::size_t topK = args.count("--top") ? static_cast<std::size_t>(std::stoul(args["--top"])) : 10;
            bool requireAll = args.count("--and") > 0;
            return search(args["--out"], args["--search"], topK, requireAll);
        }
        if (args.count("--docs")) return buildAll(args["--docs"], args["--out"]);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return usage();
}
