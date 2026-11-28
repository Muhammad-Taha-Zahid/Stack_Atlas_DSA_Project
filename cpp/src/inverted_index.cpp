#include "inverted_index.hpp"

#include <algorithm>
#include <fstream>


// I made this to put one document into the posting list of a word
void addPosting(InvertedMap& index, uint32_t wordID, uint32_t docID,
                const std::vector<uint16_t>& hits) {
    Posting newPosting;
    newPosting.docID = docID;
    newPosting.hits = hits;

    index[wordID].push_back(newPosting);
}


void sortPostings(InvertedMap& index) {
    for (auto& wordEntry : index) {
        PostingList& postingList = wordEntry.second;

        std::sort(postingList.begin(), postingList.end(),
                  [](const Posting& left, const Posting& right) {
                      return left.docID < right.docID;
                  });
    }
}


// here I write each word block into inverted.bin and note its offset in inverted.idx
bool writeInverted(const InvertedMap& index,
                   const std::string& binPath,
                   const std::string& idxPath) {
    std::ofstream binFile(binPath, std::ios::binary);
    std::ofstream idxFile(idxPath, std::ios::binary);

    if (!binFile || !idxFile) {
        return false;
    }

    uint64_t currentOffset = 0;

    for (const auto& wordEntry : index) {
        uint32_t wordID = wordEntry.first;
        const PostingList& postingList = wordEntry.second;

        uint32_t docCount = static_cast<uint32_t>(postingList.size());
        binFile.write(reinterpret_cast<const char*>(&docCount), sizeof(docCount));

        uint32_t blockLength = sizeof(docCount);

        for (const Posting& posting : postingList) {
            uint32_t docID = posting.docID;
            uint16_t hitCount = static_cast<uint16_t>(posting.hits.size());

            binFile.write(reinterpret_cast<const char*>(&docID), sizeof(docID));
            binFile.write(reinterpret_cast<const char*>(&hitCount), sizeof(hitCount));

            if (hitCount > 0) {
                binFile.write(reinterpret_cast<const char*>(posting.hits.data()),
                              hitCount * sizeof(uint16_t));
            }

            blockLength += sizeof(docID) + sizeof(hitCount) + hitCount * sizeof(uint16_t);
        }

        idxFile.write(reinterpret_cast<const char*>(&wordID), sizeof(wordID));
        idxFile.write(reinterpret_cast<const char*>(&currentOffset), sizeof(currentOffset));
        idxFile.write(reinterpret_cast<const char*>(&blockLength), sizeof(blockLength));

        currentOffset += blockLength;
    }

    return binFile.good() && idxFile.good();
}


bool readIdx(const std::string& idxPath, std::vector<IndexEntry>& entries) {
    std::ifstream idxFile(idxPath, std::ios::binary);

    if (!idxFile) {
        return false;
    }

    entries.clear();

    IndexEntry entry;

    while (idxFile.read(reinterpret_cast<char*>(&entry.wordID), sizeof(entry.wordID))) {
        idxFile.read(reinterpret_cast<char*>(&entry.offset), sizeof(entry.offset));
        idxFile.read(reinterpret_cast<char*>(&entry.length), sizeof(entry.length));

        entries.push_back(entry);
    }

    return true;
}


PostingList lookupWord(const std::string& binPath, const IndexEntry& entry) {
    PostingList result;

    std::ifstream binFile(binPath, std::ios::binary);

    if (!binFile) {
        return result;
    }

    binFile.seekg(static_cast<std::streamoff>(entry.offset));

    uint32_t docCount = 0;
    binFile.read(reinterpret_cast<char*>(&docCount), sizeof(docCount));

    for (uint32_t i = 0; i < docCount; i++) {
        Posting posting;
        uint16_t hitCount = 0;

        binFile.read(reinterpret_cast<char*>(&posting.docID), sizeof(posting.docID));
        binFile.read(reinterpret_cast<char*>(&hitCount), sizeof(hitCount));

        posting.hits.resize(hitCount);

        if (hitCount > 0) {
            binFile.read(reinterpret_cast<char*>(posting.hits.data()),
                         hitCount * sizeof(uint16_t));
        }

        result.push_back(posting);
    }

    return result;
}