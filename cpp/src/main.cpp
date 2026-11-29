// main.cpp - command line entry point of build_index.
//
// Usage:
//   build_index --docs data/sample/docs.tsv --out index     build lexicon, forward and inverted index
//   build_index --out index --lookup quicksort                print the posting list of one word
//
// Build mode runs the three passes in order:
//   pass 1  buildLexicon       docs.tsv -> word to wordID + docFreq        (lexicon)
//   pass 2  buildForwardIndex  docs.tsv -> forward_00.bin .. forward_63.bin (forward index)
//   pass 3  read every forward barrel, addPosting for each (word, doc),
//           sortPostings, writeInverted -> inverted.bin + inverted.idx      (inverted index)
// Lookup mode: word -> wordID (lexicon.txt) -> IndexEntry (inverted.idx) -> postings (inverted.bin)
#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "forward_index.hpp"
#include "hits.hpp"
#include "inverted_index.hpp"
#include "lexicon.hpp"
#include "tokenizer.hpp"

namespace {
using Clock = std::chrono::steady_clock;

double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// reads "--key value" pairs into a map
std::map<std::string, std::string> parseArgs(int argc, char** argv) {
    std::map<std::string, std::string> args;
    for (int i = 1; i + 1 < argc; i += 2) args[argv[i]] = argv[i + 1];
    return args;
}

int usage() {
    std::cerr << "usage:\n"
                "  build_index --docs <docs.tsv> --out <index_dir>\n"
                "  build_index --out <index_dir> --lookup <word>\n";
    return 1;
}

int buildAll(const std::string& docsPath, const std::string& outDir) {
    std::filesystem::create_directories(outDir);

    // PASS 1: lexicon
    Clock::time_point start = Clock::now();
    Lexicon lexicon = buildLexicon(docsPath);
    std::cout << "pass 1 lexicon:  " << lexicon.size() << " words, "
            << secondsSince(start) << " s\n";

    // PASS 2: forward index
    start = Clock::now();
    std::uint32_t docs = buildForwardIndex(docsPath, lexicon, outDir);
    std::cout << "pass 2 forward:  " << docs << " documents, "
            << secondsSince(start) << " s\n";

    // PASS 3: inverted index, built from the forward barrels one barrel at a time
    start = Clock::now();
    ForwardIndex forward(outDir, lexicon.size());
    InvertedMap inverted;
    for (int b = 0; b < kNumBarrels; ++b) {
        for (const DocRecord& record : forward.readBarrel(b)) {
            for (const WordEntry& word : record.words) {
                addPosting(inverted, word.wordID, record.docID, word.hits);
            }
        }
    }
    sortPostings(inverted);
    if (!writeInverted(inverted, outDir + "/inverted.bin", outDir + "/inverted.idx")) {
        std::cerr << "cannot write the inverted index into " << outDir << "\n";
        return 1;
    }
    std::cout << "pass 3 inverted: " << inverted.size() << " posting lists, "
            << secondsSince(start) << " s\n";

    // copy each word's position in inverted.bin into the lexicon, so lexicon.txt is complete
    std::vector<IndexEntry> entries;
    if (readIdx(outDir + "/inverted.idx", entries)) {
        for (const IndexEntry& e : entries) {
            lexicon.info(e.wordID).offset = e.offset;
            lexicon.info(e.wordID).length = e.length;
        }
    }
    lexicon.save(outDir + "/lexicon.txt");
    std::cout << "done, index written to " << outDir << "\n";
    return 0;
}

int lookup(const std::string& outDir, const std::string& rawWord) {
    // the query goes through the same tokenizer as the documents (lowercase etc.)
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

    std::vector<IndexEntry> entries;
    if (!readIdx(outDir + "/inverted.idx", entries)) {
        std::cerr << "cannot read " << outDir << "/inverted.idx, build the index first\n";
        return 1;
    }

    // entries are in wordID order, so binary search finds the word in O(log V)
    auto it = std::lower_bound(entries.begin(), entries.end(), wordID,
                            [](const IndexEntry& e, std::uint32_t id) { return e.wordID < id; });
    if (it == entries.end() || it->wordID != wordID) {
        std::cout << "\"" << word << "\" has no postings\n";
        return 0;
    }

    PostingList postings = lookupWord(outDir + "/inverted.bin", *it);
    std::cout << "\"" << word << "\" (wordID " << wordID << ") is in "
            << postings.size() << " documents:\n";
    for (const Posting& posting : postings) {
        std::cout << "  doc " << posting.docID << ":";
        for (Hit hit : posting.hits)
            std::cout << " (" << fieldName(hitField(hit)) << "," << hitPosition(hit) << ")";
        std::cout << "\n";
    }
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    std::map<std::string, std::string> args = parseArgs(argc, argv);
    if (!args.count("--out")) return usage();
    try {
        if (args.count("--lookup")) return lookup(args["--out"], args["--lookup"]);
        if (args.count("--docs")) return buildAll(args["--docs"], args["--out"]);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return usage();
}
