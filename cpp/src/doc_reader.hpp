// doc_reader.hpp - read docs.tsv one document at a time.
//
// Owner : Uswa Fatima (575207)
// Input : docs.tsv written by python/prepare_data.py (header line + 12 columns,
//         with \\ \t \n \r escapes inside text).
// Output: Document structs holding the docID and the 5 indexed text fields.
// Why   : streaming one line at a time keeps memory O(longest line), so the same
//         code works for 66 sample docs or 100,000 real ones.
//         Metadata columns (score, views, ...) are skipped for now; ranking in a
//         later deliverable will read them from the same file.
// Complexity: O(line length) per document.
#pragma once
#include <array>
#include <cstdint>
#include <fstream>
#include <string>

#include "field.hpp"

struct Document {
    std::uint32_t docID = 0;
    std::array<std::string, kNumFields> fields;   // indexed by Field
};

class DocReader {
public:
    explicit DocReader(const std::string& path);  // throws if the file cannot be opened
    bool next(Document& doc);                     // false at end of file

private:
    std::ifstream in_;
};

// Undo the escaping done by prepare_data.escape_field.
std::string unescapeField(const std::string& s);
