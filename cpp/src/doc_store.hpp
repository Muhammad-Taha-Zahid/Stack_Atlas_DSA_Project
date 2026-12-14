// doc_store.hpp - direct-seek storage and lookup for document metadata.
#pragma once

#include <cstdint>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

struct DocMeta {
    std::uint32_t docID = 0;
    std::string site;
    std::int32_t score = 0;
    std::int32_t viewCount = 0;
    std::int32_t answerCount = 0;
    bool hasAccepted = false;
    std::string creationDate;   // ISO-8601 string, e.g. "2023-05-14T10:12:00.000"
    std::uint16_t creationYear = 0;
    std::string title;
    std::string tags;
    std::string snippet;
};

// Appends or writes a single DocMeta record into an open binary stream and returns bytes written.
std::uint32_t writeDocMetaRecord(std::ofstream& binOut, const DocMeta& meta);

// Reads docsPath (12-column TSV) and writes docs_meta.bin + docs_meta.idx inside outDir.
// Returns the number of documents written.
std::uint32_t buildDocStore(const std::string& docsPath, const std::string& outDir);

// Direct-access reader backed by docs_meta.idx (in memory) and docs_meta.bin (seeked on demand).
class DocStore {
public:
    explicit DocStore(const std::string& indexDir);

    bool isOpen() const { return !entries_.empty() && binFile_.is_open(); }
    std::size_t size() const { return entries_.size(); }
    std::uint32_t maxDocID() const { return entries_.empty() ? 0 : entries_.back().docID; }
    std::uint16_t maxCreationYear() const { return maxYear_; }

    // Seeks directly to the record for docID and returns its metadata, or std::nullopt if absent.
    std::optional<DocMeta> get(std::uint32_t docID) const;

private:
    struct Entry {
        std::uint32_t docID = 0;
        std::uint64_t offset = 0;
        std::uint32_t length = 0;
    };

    std::vector<Entry> entries_;
    std::uint16_t maxYear_ = 2026;
    mutable std::ifstream binFile_;
};
