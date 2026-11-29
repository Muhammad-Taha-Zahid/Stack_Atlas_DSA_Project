// field.hpp - the five parts of a document that a hit can come from.
//
// Owner : Muhammad Taha Zahid (552980), used by every component
// Why   : the forward index, inverted index and lookup all need the same
//         numbering, so it lives in one tiny header instead of being repeated.
//         The value is stored in the top 3 bits of every hit (see hits.hpp),
//         so at most 8 fields are possible; we use 5.
#pragma once
#include <cstdint>

enum class Field : std::uint8_t { Title = 0, Tag = 1, Question = 2, Answer = 3, Code = 4 };

constexpr int kNumFields = 5;

// Human readable name, used by --lookup output.
inline const char* fieldName(Field f) {
    switch (f) {
        case Field::Title:    return "title";
        case Field::Tag:      return "tag";
        case Field::Question: return "question";
        case Field::Answer:   return "answer";
        case Field::Code:     return "code";
    }
    return "unknown";
}
