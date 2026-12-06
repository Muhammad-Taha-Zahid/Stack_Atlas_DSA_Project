#include "lookup_word.hpp"

#include <cctype>
#include <iostream>

#include "hits.hpp"
#include "tiers.hpp"


static std::string lowerCase(const std::string& text) {
    std::string result = text;

    for (char& letter : result) {
        letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    }

    return result;
}


// I made this to read only one word block from its barrel file
PostingList findPostings(const Lexicon& lexicon, const std::string& outDir,
                         const std::string& word) {
    std::uint32_t wordID = lexicon.find(lowerCase(word));

    if (wordID == Lexicon::kNotFound) {
        return PostingList();
    }

    const WordInfo& info = lexicon.info(wordID);

    if (info.length == 0) {
        return PostingList();
    }

    IndexEntry entry;
    entry.wordID = wordID;
    entry.offset = info.offset;
    entry.length = info.length;

    std::string binPath = barrelFile(outDir, Tier::Full, static_cast<int>(info.barrelID), "bin");

    return lookupWord(binPath, entry);
}


void printPostings(const Lexicon& lexicon, const std::string& outDir,
                   const std::string& word) {
    PostingList postings = findPostings(lexicon, outDir, word);

    if (postings.empty()) {
        std::cout << "no results for " << word << "\n";
        return;
    }

    std::cout << word << " is in " << postings.size() << " documents\n";

    for (const Posting& posting : postings) {
        std::cout << "doc " << posting.docID << ":";

        for (Hit hit : posting.hits) {
            std::cout << " (field " << static_cast<int>(hitField(hit))
                      << ", pos " << hitPosition(hit) << ")";
        }

        std::cout << "\n";
    }
}