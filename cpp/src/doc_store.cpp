#include "doc_store.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <vector>

#include "doc_reader.hpp"

namespace {
constexpr std::size_t kMaxSnippetLen = 160;
constexpr std::size_t kNumColumns = 12;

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

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> cols;
    cols.reserve(kNumColumns);
    std::size_t start = 0;
    while (true) {
        std::size_t tab = line.find('\t', start);
        cols.push_back(line.substr(start, tab - start));
        if (tab == std::string::npos) break;
        start = tab + 1;
    }
    return cols;
}

std::int32_t parseIntSafe(const std::string& s, std::int32_t fallback = 0) {
    if (s.empty()) return fallback;
    try {
        return static_cast<std::int32_t>(std::stol(s));
    } catch (...) {
        return fallback;
    }
}

std::uint16_t parseYear(const std::string& isoDate) {
    if (isoDate.size() < 4) return 0;
    for (int i = 0; i < 4; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(isoDate[i]))) return 0;
    }
    return static_cast<std::uint16_t>(std::stoi(isoDate.substr(0, 4)));
}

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

std::uint32_t writeDocMetaRecord(std::ofstream& binOut, const DocMeta& meta) {
    std::uint64_t startOffset = static_cast<std::uint64_t>(binOut.tellp());
    std::uint8_t acceptedByte = meta.hasAccepted ? 1 : 0;

    writeVal(binOut, meta.docID);
    writeString(binOut, meta.site);
    writeVal(binOut, meta.score);
    writeVal(binOut, meta.viewCount);
    writeVal(binOut, meta.answerCount);
    writeVal(binOut, acceptedByte);
    writeString(binOut, meta.creationDate);
    writeVal(binOut, meta.creationYear);
    writeString(binOut, meta.title);
    writeString(binOut, meta.tags);
    writeString(binOut, meta.snippet);

    std::uint64_t endOffset = static_cast<std::uint64_t>(binOut.tellp());
    return static_cast<std::uint32_t>(endOffset - startOffset);
}

std::uint32_t buildDocStore(const std::string& docsPath, const std::string& outDir) {
    std::ifstream in(docsPath, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open " + docsPath);
    }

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

    std::string header;
    std::getline(in, header);  // skip TSV header

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> cols = splitTabs(line);
        if (cols.size() != kNumColumns) continue;

        DocMeta meta;
        meta.docID = static_cast<std::uint32_t>(std::stoul(cols[0]));
        meta.site = cols[1];
        meta.score = parseIntSafe(cols[2], 0);
        meta.viewCount = parseIntSafe(cols[3], 0);
        meta.answerCount = parseIntSafe(cols[4], 0);
        meta.hasAccepted = (cols[5] == "1" || cols[5] == "true");
        meta.creationDate = cols[6];
        meta.creationYear = parseYear(meta.creationDate);
        meta.title = unescapeField(cols[7]);
        meta.tags = unescapeField(cols[8]);
        meta.snippet = makeSnippet(unescapeField(cols[9]), unescapeField(cols[10]));

        std::uint64_t offset = static_cast<std::uint64_t>(binOut.tellp());
        std::uint32_t len = writeDocMetaRecord(binOut, meta);
        if (!binOut) {
            throw std::runtime_error("error writing metadata record to " + binPath);
        }

        rows.push_back({meta.docID, offset, len});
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
        return;
    }

    Entry entry;
    while (readVal(idxIn, entry.docID) && readVal(idxIn, entry.offset) &&
           readVal(idxIn, entry.length)) {
        entries_.push_back(entry);
    }

    binFile_.open(indexDir + "/docs_meta.bin", std::ios::binary);

    // Sample up to 64 records to establish reference maxYear_ for recency scoring
    if (isOpen()) {
        std::size_t step = std::max<std::size_t>(1, entries_.size() / 64);
        std::uint16_t foundMax = 0;
        for (std::size_t i = 0; i < entries_.size(); i += step) {
            auto m = get(entries_[i].docID);
            if (m && m->creationYear > foundMax) {
                foundMax = m->creationYear;
            }
        }
        if (foundMax > 0) {
            maxYear_ = foundMax;
        }
    }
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
    std::uint8_t acceptedByte = 0;
    if (!readVal(binFile_, meta.docID) || !readString(binFile_, meta.site) ||
        !readVal(binFile_, meta.score) || !readVal(binFile_, meta.viewCount) ||
        !readVal(binFile_, meta.answerCount) || !readVal(binFile_, acceptedByte) ||
        !readString(binFile_, meta.creationDate) || !readVal(binFile_, meta.creationYear) ||
        !readString(binFile_, meta.title) || !readString(binFile_, meta.tags) ||
        !readString(binFile_, meta.snippet)) {
        return std::nullopt;
    }
    meta.hasAccepted = (acceptedByte != 0);

    return meta;
}
