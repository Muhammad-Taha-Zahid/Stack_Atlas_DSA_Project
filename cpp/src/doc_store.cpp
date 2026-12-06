#include "doc_store.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>

#include "doc_reader.hpp"
#include "field.hpp"

namespace {
constexpr std::size_t kMaxSnippetLen = 160;

template <typename T>
void writeVal(std::ofstream& out, T value) {
    out.write(reinterpret_cast<const char*>(&value), sizeof(T));
}

template <typename T>
bool readVal(std::ifstream& in, T& value) {
    in.read(reinterpret_cast<char*>(&value), sizeof(T));
    return static_cast<bool>(in);
}

void writeString(std::ofstream& out, const std::string& str) {
    std::uint32_t len = static_cast<std::uint32_t>(str.size());
    writeVal(out, len);
    if (len > 0) {
        out.write(str.data(), static_cast<std::streamsize>(len));
    }
}

bool readString(std::ifstream& in, std::string& str) {
    std::uint32_t len = 0;
    if (!readVal(in, len)) return false;
    str.resize(len);
    if (len > 0) {
        in.read(&str[0], static_cast<std::streamsize>(len));
        if (!in) return false;
    }
    return true;
}

// Collapses whitespace/newlines and truncates to a readable single-line preview.
std::string makeSnippet(const std::string& question, const std::string& answer) {
    const std::string& source = question.empty() ? answer : question;
    std::string out;
    out.reserve(std::min(source.size(), kMaxSnippetLen + 4));

    bool lastWasSpace = true;
    for (unsigned char ch : source) {
        if (std::isspace(ch)) {
            if (!lastWasSpace && !out.empty()) {
                out.push_back(' ');
                lastWasSpace = true;
            }
        } else {
            out.push_back(static_cast<char>(ch));
            lastWasSpace = false;
        }
        if (out.size() >= kMaxSnippetLen) {
            out += "...";
            break;
        }
    }
    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}
}  // namespace

std::uint32_t buildDocStore(const std::string& docsPath, const std::string& outDir) {
    std::string binPath = outDir + "/docs_meta.bin";
    std::string idxPath = outDir + "/docs_meta.idx";

    std::ofstream binOut(binPath, std::ios::binary | std::ios::trunc);
    if (!binOut) {
        throw std::runtime_error("cannot write " + binPath);
    }

    struct IdxRow {
        std::uint32_t docID;
        std::uint64_t offset;
        std::uint32_t length;
    };
    std::vector<IdxRow> rows;

    DocReader reader(docsPath);
    Document doc;
    while (reader.next(doc)) {
        std::string title = doc.fields[static_cast<int>(Field::Title)];
        std::string tags = doc.fields[static_cast<int>(Field::Tag)];
        std::string snippet = makeSnippet(doc.fields[static_cast<int>(Field::Question)],
                                          doc.fields[static_cast<int>(Field::Answer)]);

        std::uint64_t offset = static_cast<std::uint64_t>(binOut.tellp());
        writeVal(binOut, doc.docID);
        writeString(binOut, title);
        writeString(binOut, tags);
        writeString(binOut, snippet);
        std::uint64_t endOffset = static_cast<std::uint64_t>(binOut.tellp());

        if (!binOut) {
            throw std::runtime_error("error writing metadata record to " + binPath);
        }

        rows.push_back({doc.docID, offset, static_cast<std::uint32_t>(endOffset - offset)});
    }
    binOut.close();

    std::sort(rows.begin(), rows.end(),
              [](const IdxRow& a, const IdxRow& b) { return a.docID < b.docID; });

    std::ofstream idxOut(idxPath, std::ios::binary | std::ios::trunc);
    if (!idxOut) {
        throw std::runtime_error("cannot write " + idxPath);
    }
    for (const IdxRow& row : rows) {
        writeVal(idxOut, row.docID);
        writeVal(idxOut, row.offset);
        writeVal(idxOut, row.length);
    }
    if (!idxOut) {
        throw std::runtime_error("error writing metadata index to " + idxPath);
    }

    return static_cast<std::uint32_t>(rows.size());
}

DocStore::DocStore(const std::string& indexDir) {
    std::ifstream idxIn(indexDir + "/docs_meta.idx", std::ios::binary);
    if (!idxIn) {
        return;  // Optional when running on indexes built without metadata
    }

    Entry entry;
    while (readVal(idxIn, entry.docID) && readVal(idxIn, entry.offset) &&
           readVal(idxIn, entry.length)) {
        entries_.push_back(entry);
    }

    binFile_.open(indexDir + "/docs_meta.bin", std::ios::binary);
}

std::optional<DocMeta> DocStore::get(std::uint32_t docID) const {
    if (!isOpen()) {
        return std::nullopt;
    }

    auto it = std::lower_bound(
        entries_.begin(), entries_.end(), docID,
        [](const Entry& entry, std::uint32_t id) { return entry.docID < id; });

    if (it == entries_.end() || it->docID != docID) {
        return std::nullopt;
    }

    binFile_.clear();
    binFile_.seekg(static_cast<std::streamoff>(it->offset));

    DocMeta meta;
    if (!readVal(binFile_, meta.docID) || !readString(binFile_, meta.title) ||
        !readString(binFile_, meta.tags) || !readString(binFile_, meta.snippet)) {
        return std::nullopt;
    }

    return meta;
}
