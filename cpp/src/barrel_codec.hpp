#pragma once

#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace stackatlas {

// Represents one document's occurrences of a single term.
// Mirrors the 2-byte hit format (3-bit field + 13-bit position).
struct Posting {
    uint32_t doc_id = 0;
    std::vector<uint16_t> hits;

    bool operator==(const Posting& other) const noexcept {
        return doc_id == other.doc_id && hits == other.hits;
    }
};

using Doclist = std::vector<Posting>;

// Encodes a 32-bit unsigned integer using Unsigned LEB128 (VarInt).
// Each byte stores 7 payload bits; the MSB (0x80) signals more bytes follow.
inline void encode_varint(uint32_t value, std::vector<uint8_t>& out) {
    while (value >= 0x80u) {
        out.push_back(static_cast<uint8_t>((value & 0x7Fu) | 0x80u));
        value >>= 7;
    }
    out.push_back(static_cast<uint8_t>(value));
}

// Decodes a VarInt from [ptr, end), advancing `ptr` past the consumed bytes.
inline uint32_t decode_varint(const uint8_t*& ptr, const uint8_t* end) {
    uint32_t result = 0;
    unsigned shift = 0;

    while (ptr < end) {
        uint8_t byte = *ptr++;
        // Guard against malformed 5th byte overflowing uint32_t (max 4 bits in byte 5)
        if (shift == 28 && (byte & 0xF0u) != 0) {
            throw std::runtime_error("VarInt overflow in barrel");
        }
        result |= static_cast<uint32_t>(byte & 0x7Fu) << shift;
        if ((byte & 0x80u) == 0) {
            return result;
        }
        shift += 7;
        if (shift >= 35) {
            throw std::runtime_error("Corrupt VarInt (exceeds 5 bytes)");
        }
    }
    throw std::runtime_error("Unexpected EOF while decoding VarInt");
}

// Binary layout per posting:
//   [varint: doc_id_delta] [varint: hit_count] [uint16_t * hit_count]
// Precondition: `postings` is strictly sorted by ascending `doc_id`.
inline std::vector<uint8_t> encode_doclist(const Doclist& postings) {
    std::vector<uint8_t> buf;
    // Rough upfront reservation (~4 bytes per posting) to reduce reallocations
    buf.reserve(postings.size() * 4);

    uint32_t prev_doc_id = 0;
    for (size_t i = 0; i < postings.size(); ++i) {
        const auto& p = postings[i];
        if (i > 0 && p.doc_id <= prev_doc_id) {
            throw std::invalid_argument("Doclist must be strictly sorted by ascending doc_id");
        }

        uint32_t delta = (i == 0) ? p.doc_id : (p.doc_id - prev_doc_id);
        prev_doc_id = p.doc_id;

        encode_varint(delta, buf);
        encode_varint(static_cast<uint32_t>(p.hits.size()), buf);

        const size_t hits_bytes = p.hits.size() * sizeof(uint16_t);
        if (hits_bytes > 0) {
            const size_t old_size = buf.size();
            buf.resize(old_size + hits_bytes);
            std::memcpy(buf.data() + old_size, p.hits.data(), hits_bytes);
        }
    }
    return buf;
}

// Decodes a byte slice [data, data + len) directly into a Doclist.
// Designed for zero-copy slices from mmap'd barrel files.
inline Doclist decode_doclist(const uint8_t* data, size_t len) {
    Doclist postings;
    if (len == 0) {
        return postings;
    }
    if (data == nullptr) {
        throw std::invalid_argument("Null data pointer with non-zero length");
    }

    const uint8_t* ptr = data;
    const uint8_t* end = data + len;
    uint32_t prev_doc_id = 0;
    bool first = true;

    while (ptr < end) {
        uint32_t delta = decode_varint(ptr, end);
        uint32_t hit_count = decode_varint(ptr, end);

        const size_t hits_bytes = static_cast<size_t>(hit_count) * sizeof(uint16_t);
        if (static_cast<size_t>(end - ptr) < hits_bytes) {
            throw std::runtime_error("Truncated hit list in barrel");
        }

        uint32_t doc_id = first ? delta : (prev_doc_id + delta);
        first = false;
        prev_doc_id = doc_id;

        Posting p;
        p.doc_id = doc_id;
        p.hits.resize(hit_count);
        if (hits_bytes > 0) {
            std::memcpy(p.hits.data(), ptr, hits_bytes);
            ptr += hits_bytes;
        }
        postings.push_back(std::move(p));
    }
    return postings;
}

} // namespace stackatlas
