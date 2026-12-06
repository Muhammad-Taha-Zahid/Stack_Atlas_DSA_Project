#include <gtest/gtest.h>

#include <filesystem>
#include <map>
#include <vector>

#include "../src/build_inverted.hpp"
#include "../src/hits.hpp"
#include "../src/inverted_index.hpp"
#include "../src/tiers.hpp"


static const std::string kDir = "test_out/build_inverted";


// every document gets five words spread over the whole wordID range,
// so one forward barrel holds words of more than one inverted barrel
static std::vector<WordHit> makeDocument(int docID, std::uint32_t vocab) {
    std::vector<WordHit> occurrences;

    for (int i = 0; i < 5; i++) {
        std::uint32_t wordID = (docID * 7 + i * 29) % vocab;
        Field field = (i % 2 == 0) ? Field::Title : Field::Answer;
        occurrences.push_back({wordID, packHit(field, i)});
    }

    return occurrences;
}


// reads the full posting list of one word straight from its barrel file
static PostingList readFull(const Lexicon& lexicon, std::uint32_t wordID) {
    const WordInfo& info = lexicon.info(wordID);
    IndexEntry entry{wordID, info.offset, info.length};
    std::string path = barrelFile(kDir, Tier::Full, static_cast<int>(info.barrelID), "bin");
    return lookupWord(path, entry);
}


// I made this test to check that every word ends up in its own barrel, in both tiers
TEST(BuildInvertedTest, EveryWordLandsInItsBarrelInBothTiers) {
    std::filesystem::remove_all(kDir);
    std::filesystem::create_directories(kDir);

    const std::uint32_t vocab = 130;

    Lexicon lexicon;

    for (std::uint32_t id = 0; id < vocab; id++) {
        lexicon.addWord("w" + std::to_string(id));
    }

    std::map<std::uint32_t, std::map<std::uint32_t, Hit>> expected;

    ForwardIndex forward(kDir, vocab);
    forward.open();

    for (int docID = 0; docID < 20; docID++) {
        std::vector<WordHit> occurrences = makeDocument(docID, vocab);

        for (const WordHit& occurrence : occurrences) {
            expected[occurrence.wordID][docID] = occurrence.hit;
        }

        forward.addDocument(docID, occurrences);
    }

    forward.close();

    for (const auto& word : expected) {
        lexicon.info(word.first).docFreq = static_cast<std::uint32_t>(word.second.size());
    }

    BarrelMap barrelMap = BarrelMap::balanced(lexicon, 7);
    std::uint32_t written = buildInvertedIndex(forward, lexicon, barrelMap, kDir);

    EXPECT_EQ(written, expected.size());

    for (std::uint32_t id = 0; id < vocab; id++) {
        const WordInfo& info = lexicon.info(id);

        EXPECT_EQ(static_cast<int>(info.barrelID), barrelMap.barrelOf(id));

        if (expected.count(id) == 0) {
            EXPECT_EQ(info.length, 0u);
            EXPECT_EQ(info.shortLength, 0u);
            continue;
        }

        const std::map<std::uint32_t, Hit>& documents = expected.at(id);

        PostingList full = readFull(lexicon, id);
        ASSERT_EQ(full.size(), documents.size());

        std::vector<std::uint32_t> shortDocs;
        std::size_t position = 0;

        for (const auto& document : documents) {
            EXPECT_EQ(full[position].docID, document.first);
            ASSERT_EQ(full[position].hits.size(), 1u);
            EXPECT_EQ(full[position].hits[0], document.second);

            if (isShortHit(document.second)) {
                shortDocs.push_back(document.first);
            }

            position++;
        }

        if (shortDocs.empty()) {
            EXPECT_EQ(info.shortLength, 0u);
            continue;
        }

        IndexEntry shortEntry{id, info.shortOffset, info.shortLength};
        std::string shortPath = barrelFile(kDir, Tier::Short, static_cast<int>(info.barrelID), "bin");
        PostingList shortList = lookupWord(shortPath, shortEntry);

        ASSERT_EQ(shortList.size(), shortDocs.size());

        for (std::size_t i = 0; i < shortList.size(); i++) {
            EXPECT_EQ(shortList[i].docID, shortDocs[i]);
            EXPECT_TRUE(isShortHit(shortList[i].hits[0]));
        }
    }
}


// with 3 words and 8 barrels most barrels are empty, so no files should be made for them
TEST(BuildInvertedTest, EmptyBarrelsAreSkipped) {
    std::filesystem::remove_all(kDir);
    std::filesystem::create_directories(kDir);

    Lexicon lexicon;
    lexicon.addWord("tree");
    lexicon.addWord("hash");
    lexicon.addWord("heap");

    ForwardIndex forward(kDir, lexicon.size());
    forward.open();

    std::vector<WordHit> first = {{0, packHit(Field::Title, 0)}, {1, packHit(Field::Answer, 2)}};
    std::vector<WordHit> second = {{1, packHit(Field::Tag, 0)}, {2, packHit(Field::Code, 1)}};
    forward.addDocument(0, first);
    forward.addDocument(1, second);
    forward.close();

    lexicon.info(0).docFreq = 1;
    lexicon.info(1).docFreq = 2;
    lexicon.info(2).docFreq = 1;

    BarrelMap barrelMap = BarrelMap::equalRanges(lexicon, 8);
    std::uint32_t written = buildInvertedIndex(forward, lexicon, barrelMap, kDir);

    EXPECT_EQ(written, 3u);

    for (int barrelID = 0; barrelID < 3; barrelID++) {
        EXPECT_TRUE(std::filesystem::exists(barrelFile(kDir, Tier::Full, barrelID, "bin")));
        EXPECT_TRUE(std::filesystem::exists(barrelFile(kDir, Tier::Short, barrelID, "idx")));
    }

    for (int barrelID = 3; barrelID < 8; barrelID++) {
        EXPECT_FALSE(std::filesystem::exists(barrelFile(kDir, Tier::Full, barrelID, "bin")));
        EXPECT_FALSE(std::filesystem::exists(barrelFile(kDir, Tier::Short, barrelID, "bin")));
    }

    // hash is in both documents, only the tag hit of document 1 is in the short tier
    EXPECT_EQ(readFull(lexicon, 1).size(), 2u);
    EXPECT_EQ(lexicon.info(1).shortLength, 4u + 4u + 2u + 2u);
    EXPECT_EQ(lexicon.info(2).shortLength, 0u);
}
