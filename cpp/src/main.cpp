// main.cpp - command line entry point of build_index.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "barrel_loader.hpp"
#include "barrels.hpp"
#include "build_inverted.hpp"
#include "delta_barrel.hpp"
#include "doc_store.hpp"
#include "forward_index.hpp"
#include "hits.hpp"
#include "lexicon.hpp"
#include "lookup_word.hpp"
#include "search.hpp"
#include "semantic.hpp"
#include "tokenizer.hpp"
#include "trie.hpp"

namespace {
using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

double millisSince(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// Reads VmRSS and VmHWM (peak RSS) in MB on Linux (/proc/self/status).
std::pair<double, double> readMemoryMB() {
    std::ifstream in("/proc/self/status");
    double rssMB = 0.0;
    double hwmMB = 0.0;
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("VmRSS:", 0) == 0) {
            std::istringstream iss(line.substr(6));
            double kb = 0.0;
            iss >> kb;
            rssMB = kb / 1024.0;
        } else if (line.rfind("VmHWM:", 0) == 0) {
            std::istringstream iss(line.substr(6));
            double kb = 0.0;
            iss >> kb;
            hwmMB = kb / 1024.0;
        }
    }
    return {rssMB, hwmMB};
}

std::map<std::string, std::string> parseArgs(int argc, char** argv) {
    std::map<std::string, std::string> args;
    for (int i = 1; i < argc; ++i) {
        std::string key = argv[i];
        if (key == "--and" || key == "--serve" || key == "--accepted" || key == "--benchmark") {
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
                 "  build_index --out <index_dir> --search \"<words>\" [--top <k>] [--and]\n"
                 "  build_index --out <index_dir> --suggest \"<text>\"\n"
                 "  build_index --out <index_dir> --similar \"<words>\" --glove <file>\n"
                 "  build_index --out <index_dir> --add-json <file.json>\n"
                 "  build_index --out <index_dir> --add-txt <file.txt> [--title \"...\"] [--tags \"...\"]\n"
                 "  build_index --out <index_dir> --add-doc \"<title>\" [--question \"...\"] [--answer \"...\"] [--tags \"...\"] [--score N] [--views N] [--accepted] [--date YYYY-MM-DD]\n"
                 "  build_index --out <index_dir> --benchmark\n"
                 "  build_index --out <index_dir> --serve [--glove <file>]\n";
    return 1;
}

int buildAll(const std::string& docsPath, const std::string& outDir) {
    std::filesystem::create_directories(outDir);

    Clock::time_point start = Clock::now();
    Lexicon lexicon = buildLexicon(docsPath);
    std::cout << "pass 1 lexicon:  " << lexicon.size() << " words, "
              << secondsSince(start) << " s\n";

    start = Clock::now();
    std::uint32_t docs = buildForwardIndex(docsPath, lexicon, outDir);
    buildDocStore(docsPath, outDir);
    std::cout << "pass 2 forward:  " << docs << " documents, "
              << secondsSince(start) << " s\n";

    start = Clock::now();
    ForwardIndex forward(outDir, lexicon.size());
    BarrelMap barrelMap = BarrelMap::balanced(lexicon, kNumBarrels);
    std::uint32_t words = buildInvertedIndex(forward, lexicon, barrelMap, outDir);
    barrelMap.save(outDir + "/barrels.txt");
    std::cout << "pass 3 inverted: " << words << " posting lists in "
              << barrelMap.numBarrels() << " barrels, " << secondsSince(start) << " s\n";

    lexicon.save(outDir + "/lexicon.txt");
    std::cout << "done, index written to " << outDir << "\n";
    return 0;
}

int lookup(const Lexicon& lexicon, const std::string& outDir, const std::string& rawWord) {
    std::vector<std::string> tokens = tokenize(rawWord);
    if (tokens.empty()) {
        std::cout << "\"" << rawWord << "\" is not a searchable word\n";
        return 0;
    }
    const std::string& word = tokens[0];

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

int query(const Lexicon& lexicon, const std::string& outDir, const std::string& rawQuery) {
    std::vector<std::string> words = tokenize(rawQuery);
    if (words.empty()) {
        std::cout << "\"" << rawQuery << "\" has no searchable words\n";
        return 0;
    }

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

void printSearchResponse(const SearchResponse& response, double elapsedSec) {
    if (response.queryWords.empty() || response.results.empty()) {
        std::cout << "no matching documents found\n";
        return;
    }

    std::cout << "found " << response.totalCandidates << " candidate documents in "
              << std::fixed << std::setprecision(4) << elapsedSec << " s"
              << " (tier: " << (response.tierUsed == Tier::Short ? "short" : "full") << ")\n";

    for (std::size_t i = 0; i < response.results.size(); ++i) {
        const SearchResult& res = response.results[i];
        std::cout << "\n" << (i + 1) << ". [doc " << res.docID << "] "
                  << (res.title.empty() ? "(untitled)" : res.title)
                  << "  (score: " << std::fixed << std::setprecision(2) << res.score
                  << ", matched: " << res.matchedTerms << "/" << response.queryWords.size()
                  << ", postScore: " << res.postScore
                  << ", views: " << res.viewCount
                  << ", accepted: " << (res.hasAccepted ? "yes" : "no")
                  << (res.creationDate.empty() ? "" : (", date: " + res.creationDate.substr(0, 10)))
                  << ")\n";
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
}

int search(const std::string& outDir, const std::string& rawQuery,
           std::size_t topK, bool requireAll) {
    Clock::time_point start = Clock::now();

    Lexicon lexicon;
    lexicon.load(outDir + "/lexicon.txt");

    SearchEngine engine(lexicon, outDir);
    SearchResponse response = engine.search(rawQuery, topK, requireAll);
    printSearchResponse(response, secondsSince(start));
    return 0;
}

Lexicon loadLexicon(const std::string& outDir) {
    Lexicon lexicon;
    lexicon.load(outDir + "/lexicon.txt");
    return lexicon;
}

std::uint32_t nextStartingDocID(const std::string& outDir) {
    DocStore ds(outDir);
    return ds.isOpen() ? (ds.maxDocID() + 1) : 0;
}

int ingestAndMergeCli(const std::string& outDir, std::map<std::string, std::string>& args) {
    Clock::time_point start = Clock::now();
    DeltaBarrel delta(outDir, nextStartingDocID(outDir));

    if (args.count("--add-json")) {
        auto ids = delta.ingestJsonFile(args["--add-json"]);
        std::cout << "ingested " << ids.size() << " JSON document(s) into delta barrel\n";
    } else if (args.count("--add-txt")) {
        std::uint32_t id = delta.ingestTextFile(
            args["--add-txt"],
            args.count("--title") ? args["--title"] : "",
            args.count("--tags") ? args["--tags"] : "plaintext");
        std::cout << "ingested text file as docID " << id << "\n";
    } else if (args.count("--add-doc")) {
        RawDocumentInput doc;
        doc.title = args["--add-doc"];
        doc.question = args["--question"];
        doc.answer = args["--answer"];
        doc.tags = args.count("--tags") ? args["--tags"] : "manual";
        doc.code = args["--code"];
        if (args.count("--score")) doc.score = std::stoi(args["--score"]);
        if (args.count("--views")) doc.viewCount = std::stoi(args["--views"]);
        if (args.count("--accepted")) doc.hasAccepted = true;
        if (args.count("--date")) doc.creationDate = args["--date"];
        std::uint32_t id = delta.ingestDocument(doc);
        std::cout << "ingested manual document as docID " << id << "\n";
    }

    delta.triggerAsyncMerge();
    delta.waitForMerge();

    double elapsed = secondsSince(start);
    std::cout << "merged delta barrel to disk in " << std::fixed << std::setprecision(4)
              << elapsed << " s (limit: < 60.0 s)\n";
    return elapsed < 60.0 ? 0 : 1;
}

int runBenchmark(const std::string& outDir) {
    std::cout << "=== StackAtlas Index Benchmark ===\n";
    Clock::time_point loadStart = Clock::now();
    Lexicon lexicon = loadLexicon(outDir);
    DeltaBarrel delta(outDir, nextStartingDocID(outDir));
    SearchEngine engine(lexicon, outDir, ScoreWeights{}, 10, &delta);
    double loadMs = millisSince(loadStart);

    DocStore ds(outDir);
    auto [rssAfterLoad, hwmAfterLoad] = readMemoryMB();
    std::cout << "Documents indexed : " << ds.size() << "\n";
    std::cout << "Lexicon terms     : " << lexicon.size() << "\n";
    std::cout << "Startup load time : " << std::fixed << std::setprecision(2) << loadMs << " ms\n";
    std::cout << "Memory after load : RSS = " << rssAfterLoad << " MB, Peak HWM = " << hwmAfterLoad << " MB\n\n";

    // Pick 1-word and 5-word queries from real lexicon terms (preferring medium-to-high frequency words)
    std::vector<std::string> candidateWords;
    for (std::uint32_t id = 0; id < lexicon.size(); ++id) {
        if (lexicon.info(id).docFreq >= 20 && lexicon.word(id).size() >= 4) {
            candidateWords.push_back(lexicon.word(id));
        }
        if (candidateWords.size() >= 25) break;
    }
    if (candidateWords.empty() && lexicon.size() > 0) {
        candidateWords.push_back(lexicon.word(0));
    }

    // 1. 1-word query benchmark (< 500 ms)
    double maxOneWordMs = 0.0;
    double sumOneWordMs = 0.0;
    std::size_t oneWordRuns = std::min<std::size_t>(5, candidateWords.size());
    for (std::size_t i = 0; i < oneWordRuns; ++i) {
        Clock::time_point qStart = Clock::now();
        SearchResponse r = engine.search(candidateWords[i], 10, false);
        double ms = millisSince(qStart);
        maxOneWordMs = std::max(maxOneWordMs, ms);
        sumOneWordMs += ms;
        std::cout << "[1-word] \"" << candidateWords[i] << "\" -> "
                  << r.totalCandidates << " hits in " << ms << " ms\n";
    }
    double avgOneWordMs = oneWordRuns > 0 ? (sumOneWordMs / oneWordRuns) : 0.0;

    // 2. 5-word query benchmark (< 1500 ms)
    std::string fiveWordQuery;
    for (std::size_t i = 0; i < 5 && !candidateWords.empty(); ++i) {
        if (i > 0) fiveWordQuery += ' ';
        fiveWordQuery += candidateWords[i % candidateWords.size()];
    }
    Clock::time_point q5Start = Clock::now();
    SearchResponse r5 = engine.search(fiveWordQuery, 10, false);
    double fiveWordMs = millisSince(q5Start);
    std::cout << "[5-word] \"" << fiveWordQuery << "\" -> "
              << r5.totalCandidates << " hits in " << fiveWordMs << " ms\n\n";

    // 3. Non-blocking delta ingestion + concurrent search + merge (< 60 s)
    Clock::time_point deltaStart = Clock::now();
    for (int i = 0; i < 25; ++i) {
        RawDocumentInput d;
        d.title = "Nonblocking delta benchmark document " + std::to_string(i);
        d.tags = "benchmark delta concurrency";
        d.question = "How does non blocking delta barrel merging keep search fast?";
        d.answer = "Active searches read shared snapshots while background workers merge.";
        d.score = 10 + i;
        d.viewCount = 500 * (i + 1);
        d.hasAccepted = (i % 2 == 0);
        delta.ingestDocument(d);
    }

    std::atomic<bool> stopReaders{false};
    std::atomic<std::size_t> concurrentQueries{0};
    std::thread readerThread([&]() {
        while (!stopReaders.load()) {
            engine.search("nonblocking delta benchmark", 5, true);
            concurrentQueries.fetch_add(1);
        }
    });

    delta.triggerAsyncMerge();
    delta.waitForMerge();
    stopReaders.store(true);
    readerThread.join();
    engine.reloadMetadata();
    double deltaTotalSec = secondsSince(deltaStart);

    auto [rssFinal, hwmFinal] = readMemoryMB();

    std::cout << "=== Benchmark Summary ===\n";
    std::cout << "1-word avg / max  : " << avgOneWordMs << " ms / " << maxOneWordMs
              << " ms  [" << (maxOneWordMs < 500.0 ? "PASS < 500 ms" : "FAIL") << "]\n";
    std::cout << "5-word latency    : " << fiveWordMs << " ms"
              << "  [" << (fiveWordMs < 1500.0 ? "PASS < 1500 ms" : "FAIL") << "]\n";
    std::cout << "Delta ingest+merge: " << deltaTotalSec << " s ("
              << concurrentQueries.load() << " concurrent searches served during merge)"
              << "  [" << (deltaTotalSec < 60.0 ? "PASS < 60 s" : "FAIL") << "]\n";
    std::cout << "Peak Memory (HWM) : " << hwmFinal << " MB (RSS: " << rssFinal << " MB)\n";

    return (maxOneWordMs < 500.0 && fiveWordMs < 1500.0 && deltaTotalSec < 60.0) ? 0 : 1;
}

void printSuggestions(const Trie& trie, const std::string& text) {
    for (const std::string& s : trie.suggest(text)) std::cout << s << "\n";
}

void printSimilar(const SemanticIndex& semantic, const std::string& text) {
    for (const std::string& word : tokenize(text)) {
        for (const Similar& s : semantic.similar(word)) {
            std::cout << word << "\t" << s.word << "\t" << s.similarity << "\n";
        }
    }
}

std::vector<std::string> splitPipe(const std::string& s) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        std::size_t pos = s.find('|', start);
        out.push_back(s.substr(start, pos - start));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}

int serve(const std::string& outDir, const std::string& glovePath) {
    auto lexiconPtr = std::make_shared<Lexicon>(loadLexicon(outDir));
    std::mutex lexMutex;

    DeltaBarrel delta(outDir, nextStartingDocID(outDir));
    SearchEngine engine(*lexiconPtr, outDir, ScoreWeights{}, 10, &delta);
    Trie trie(*lexiconPtr);
    SemanticIndex semantic;
    if (!glovePath.empty()) semantic.load(glovePath, *lexiconPtr);

    std::string line;
    while (std::getline(std::cin, line)) {
        std::size_t tab = line.find('\t');
        std::string command = line.substr(0, tab);
        std::string text = tab == std::string::npos ? "" : line.substr(tab + 1);
        try {
            if (command == "suggest") {
                printSuggestions(trie, text);
            } else if (command == "similar") {
                printSimilar(semantic, text);
            } else if (command == "lookup") {
                std::shared_ptr<Lexicon> snap;
                {
                    std::lock_guard lk(lexMutex);
                    snap = lexiconPtr;
                }
                lookup(*snap, outDir, text);
            } else if (command == "query") {
                std::shared_ptr<Lexicon> snap;
                {
                    std::lock_guard lk(lexMutex);
                    snap = lexiconPtr;
                }
                query(*snap, outDir, text);
            } else if (command == "search") {
                Clock::time_point start = Clock::now();
                SearchResponse response = engine.search(text, 20, false);
                printSearchResponse(response, secondsSince(start));
            } else if (command == "add_json") {
                auto ids = delta.ingestJsonFile(text);
                std::cout << "ingested " << ids.size() << " docs\n";
            } else if (command == "add_txt") {
                std::uint32_t id = delta.ingestTextFile(text);
                std::cout << "ingested docID " << id << "\n";
            } else if (command == "add_doc") {
                auto cols = splitPipe(text);
                RawDocumentInput d;
                if (cols.size() > 0) d.title = cols[0];
                if (cols.size() > 1) d.tags = cols[1];
                if (cols.size() > 2) d.question = cols[2];
                if (cols.size() > 3) d.answer = cols[3];
                if (cols.size() > 4) d.code = cols[4];
                if (cols.size() > 5 && !cols[5].empty()) d.score = std::stoi(cols[5]);
                if (cols.size() > 6 && !cols[6].empty()) d.viewCount = std::stoi(cols[6]);
                if (cols.size() > 7) d.hasAccepted = (cols[7] == "1" || cols[7] == "true");
                if (cols.size() > 8 && !cols[8].empty()) d.creationDate = cols[8];
                std::uint32_t id = delta.ingestDocument(d);
                std::cout << "ingested docID " << id << "\n";
            } else if (command == "merge_delta") {
                bool started = delta.triggerAsyncMerge([&]() {
                    engine.reloadMetadata();
                });
                std::cout << (started ? "merge started\n" : "nothing to merge or already running\n");
            }
        } catch (const std::exception& e) {
            std::cout << "error: " << e.what() << "\n";
        }
        std::cout << "." << std::endl;
    }
    delta.waitForMerge();
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    std::map<std::string, std::string> args = parseArgs(argc, argv);
    if (!args.count("--out")) return usage();
    try {
        if (args.count("--serve")) return serve(args["--out"], args["--glove"]);
        if (args.count("--benchmark")) return runBenchmark(args["--out"]);
        if (args.count("--add-json") || args.count("--add-txt") || args.count("--add-doc")) {
            return ingestAndMergeCli(args["--out"], args);
        }
        if (args.count("--lookup"))
            return lookup(loadLexicon(args["--out"]), args["--out"], args["--lookup"]);
        if (args.count("--query"))
            return query(loadLexicon(args["--out"]), args["--out"], args["--query"]);
        if (args.count("--suggest")) {
            Lexicon lexicon = loadLexicon(args["--out"]);
            printSuggestions(Trie(lexicon), args["--suggest"]);
            return 0;
        }
        if (args.count("--similar")) {
            Lexicon lexicon = loadLexicon(args["--out"]);
            SemanticIndex semantic;
            semantic.load(args["--glove"], lexicon);
            printSimilar(semantic, args["--similar"]);
            return 0;
        }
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
