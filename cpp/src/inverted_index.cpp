#include "inverted_index.hpp"
#include "barrel_codec.hpp"

#include <algorithm>
#include <fstream>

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

        stackatlas::Doclist doclist;
        doclist.reserve(postingList.size());
        for (const Posting& p : postingList) {
            doclist.push_back(stackatlas::Posting{p.docID, p.hits});
        }

        std::vector<uint8_t> encoded = stackatlas::encode_doclist(doclist);
        uint32_t blockLength = static_cast<uint32_t>(encoded.size());

        if (blockLength > 0) {
            binFile.write(reinterpret_cast<const char*>(encoded.data()),
                          static_cast<std::streamsize>(blockLength));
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
    if (entry.length == 0) {
        return result;
    }

    std::ifstream binFile(binPath, std::ios::binary);
    if (!binFile) {
        return result;
    }

    binFile.seekg(static_cast<std::streamoff>(entry.offset));

    std::vector<uint8_t> raw(entry.length);
    binFile.read(reinterpret_cast<char*>(raw.data()),
                 static_cast<std::streamsize>(entry.length));
    if (!binFile) {
        return result;
    }

    stackatlas::Doclist decoded = stackatlas::decode_doclist(raw.data(), raw.size());
    result.reserve(decoded.size());
    for (auto& p : decoded) {
        Posting posting;
        posting.docID = p.doc_id;
        posting.hits = std::move(p.hits);
        result.push_back(std::move(posting));
    }

    return result;
}
