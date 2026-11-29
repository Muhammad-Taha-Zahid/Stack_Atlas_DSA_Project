// doc_reader.cpp - see doc_reader.hpp. Owner: Uswa Fatima (575207)
#include "doc_reader.hpp"

#include <stdexcept>
#include <vector>

namespace {
constexpr std::size_t kNumColumns = 12;
// Column numbers in docs.tsv (see docs/DESIGN.md).
constexpr std::size_t kColDocID = 0, kColTitle = 7, kColTags = 8,
                    kColQuestion = 9, kColAnswer = 10, kColCode = 11;

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> cols;
    std::size_t start = 0;
    while (true) {
        std::size_t tab = line.find('\t', start);
        cols.push_back(line.substr(start, tab - start));
        if (tab == std::string::npos) break;
        start = tab + 1;
    }
    return cols;
}
}  // namespace

std::string unescapeField(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[i + 1];
            if (n == 't' || n == 'n' || n == 'r' || n == '\\') {
                out += (n == 't') ? '\t' : (n == 'n') ? '\n' : (n == 'r') ? '\r' : '\\';
                ++i;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

DocReader::DocReader(const std::string& path) : in_(path, std::ios::binary) {
    if (!in_) throw std::runtime_error("cannot open " + path);
    std::string header;
    std::getline(in_, header);                    // skip the column names
}

bool DocReader::next(Document& doc) {
    std::string line;
    while (std::getline(in_, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();   // Windows line ending
        std::vector<std::string> cols = splitTabs(line);
        if (cols.size() != kNumColumns) continue;                    // skip malformed lines
        doc.docID = static_cast<std::uint32_t>(std::stoul(cols[kColDocID]));
        doc.fields[static_cast<int>(Field::Title)]    = unescapeField(cols[kColTitle]);
        doc.fields[static_cast<int>(Field::Tag)]      = unescapeField(cols[kColTags]);
        doc.fields[static_cast<int>(Field::Question)] = unescapeField(cols[kColQuestion]);
        doc.fields[static_cast<int>(Field::Answer)]   = unescapeField(cols[kColAnswer]);
        doc.fields[static_cast<int>(Field::Code)]     = unescapeField(cols[kColCode]);
        return true;
    }
    return false;
}
