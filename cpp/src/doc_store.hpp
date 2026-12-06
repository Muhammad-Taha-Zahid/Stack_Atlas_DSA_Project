// doc_store.hpp - direct-seek storage and lookup for document metadata (title, tags, snippet).
#pragma once

#include <cstdint>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

struct DocMeta {
    std::uint32_t docID = 0;
    std::string title;
    std::string tags;
    std::string snippet;
};

// Reads docsPath via DocReader and writes docs_meta.bin + docs_meta.idx inside outDir.
// Returns the number of documents written.
std::uint32_t buildDocStore(const std::string& docsPath, const std::string& outDir);

// Direct-access reader backed by docs_meta.idx (in memory) and docs_meta.bin (seeked on demand).
class DocStore {
public:
    explicit DocStore(const std::string& indexDir);

    bool isOpen() const { return !entries_.empty() && binFile_.is_open(); }
    std::size_t size() const { return entries_.size(); }

    // Seeks directly to the record for docID and returns its metadata, or std::nullopt if absent.
    std::optional<DocMeta> get(std::uint32_t docID) const;

private:
    struct Entry {
        std::uint32_t docID = 0;
        std::uint64_t offset = 0;
        std::uint32_t length = 0;
    };

    std::vector<Entry> entries_;
    mutable std::ifstream binFile_;
};
