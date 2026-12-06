#include "barrel_loader.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>


// turns the bytes of one word block into a posting list, same layout as writeInverted
static PostingList parseBlock(const std::vector<char>& bytes) {
    PostingList result;
    std::size_t position = 0;

    auto take = [&](void* target, std::size_t size) {
        if (position + size > bytes.size()) {
            throw std::runtime_error("posting block is shorter than its length");
        }

        std::memcpy(target, bytes.data() + position, size);
        position += size;
    };

    std::uint32_t docCount = 0;
    take(&docCount, sizeof(docCount));

    for (std::uint32_t i = 0; i < docCount; i++) {
        Posting posting;
        std::uint16_t hitCount = 0;

        take(&posting.docID, sizeof(posting.docID));
        take(&hitCount, sizeof(hitCount));

        posting.hits.resize(hitCount);

        if (hitCount > 0) {
            take(posting.hits.data(), hitCount * sizeof(std::uint16_t));
        }

        result.push_back(std::move(posting));
    }

    return result;
}


std::size_t countCommonDocs(const std::vector<PostingList>& lists) {
    if (lists.empty()) {
        return 0;
    }

    std::vector<std::uint32_t> common;

    for (const Posting& posting : lists[0]) {
        common.push_back(posting.docID);
    }

    for (std::size_t i = 1; i < lists.size() && !common.empty(); i++) {
        std::vector<std::uint32_t> kept;
        std::size_t left = 0;
        std::size_t right = 0;

        while (left < common.size() && right < lists[i].size()) {
            if (common[left] < lists[i][right].docID) {
                left++;
            } else if (common[left] > lists[i][right].docID) {
                right++;
            } else {
                kept.push_back(common[left]);
                left++;
                right++;
            }
        }

        common = std::move(kept);
    }

    return common.size();
}


BarrelLoader::BarrelLoader(const Lexicon& lexicon, const std::string& indexDir,
                           std::size_t minDocs)
    : lexicon_(lexicon), indexDir_(indexDir), minDocs_(minDocs) {
}


// I made this to open each barrel file once and read only the blocks of the query words
std::vector<PostingList> BarrelLoader::readTier(const std::vector<std::uint32_t>& wordIDs,
                                                Tier tier) {
    std::vector<PostingList> lists(wordIDs.size());

    // barrelID -> positions in wordIDs, so the words of one barrel share one open file
    std::map<std::uint32_t, std::vector<std::size_t>> byBarrel;

    for (std::size_t i = 0; i < wordIDs.size(); i++) {
        const WordInfo& info = lexicon_.info(wordIDs[i]);
        std::uint32_t length = (tier == Tier::Full) ? info.length : info.shortLength;

        if (length > 0) {
            byBarrel[info.barrelID].push_back(i);
        }
    }

    for (const auto& barrel : byBarrel) {
        std::string path = barrelFile(indexDir_, tier, static_cast<int>(barrel.first), "bin");
        std::ifstream file(path, std::ios::binary);

        if (!file) {
            throw std::runtime_error("cannot open " + path);
        }

        if (tier == Tier::Full) {
            stats_.fullBarrelsOpened++;
        } else {
            stats_.shortBarrelsOpened++;
        }

        for (std::size_t position : barrel.second) {
            const WordInfo& info = lexicon_.info(wordIDs[position]);
            std::uint64_t offset = (tier == Tier::Full) ? info.offset : info.shortOffset;
            std::uint32_t length = (tier == Tier::Full) ? info.length : info.shortLength;

            std::vector<char> bytes(length);
            file.seekg(static_cast<std::streamoff>(offset));
            file.read(bytes.data(), static_cast<std::streamsize>(length));

            if (!file) {
                throw std::runtime_error("cannot read a posting block from " + path);
            }

            if (tier == Tier::Full) {
                stats_.fullBytesRead += length;
            } else {
                stats_.shortBytesRead += length;
            }

            lists[position] = parseBlock(bytes);
        }
    }

    return lists;
}


QueryLists BarrelLoader::load(const std::vector<std::string>& words) {
    stats_ = LoadStats();

    QueryLists result;
    std::vector<std::uint32_t> wordIDs;

    for (const std::string& word : words) {
        std::uint32_t wordID = lexicon_.find(word);

        if (wordID == Lexicon::kNotFound) {
            continue;
        }

        if (std::find(wordIDs.begin(), wordIDs.end(), wordID) != wordIDs.end()) {
            continue;
        }

        wordIDs.push_back(wordID);
        result.words.push_back(word);
    }

    if (wordIDs.empty()) {
        return result;
    }

    result.lists = readTier(wordIDs, Tier::Short);
    result.tier = Tier::Short;
    result.commonDocs = countCommonDocs(result.lists);

    if (result.commonDocs < minDocs_) {
        result.lists = readTier(wordIDs, Tier::Full);
        result.tier = Tier::Full;
        result.commonDocs = countCommonDocs(result.lists);
    }

    return result;
}


void BarrelLoader::printStats(std::ostream& out) const {
    out << "barrels opened: " << stats_.barrelsOpened() << " ("
        << stats_.shortBarrelsOpened << " short, " << stats_.fullBarrelsOpened << " full), "
        << "bytes read: " << stats_.bytesRead() << " ("
        << stats_.shortBytesRead << " short, " << stats_.fullBytesRead << " full)\n";
}
