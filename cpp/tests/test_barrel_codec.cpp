#include "barrel_codec.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace stackatlas;

static void test_varint_boundaries() {
    const std::vector<uint32_t> values = {
        0, 1, 127, 128, 16383, 16384, 2097151, 2097152,
        100000, std::numeric_limits<uint32_t>::max()
    };

    for (uint32_t v : values) {
        std::vector<uint8_t> buf;
        encode_varint(v, buf);
        const uint8_t* ptr = buf.data();
        uint32_t decoded = decode_varint(ptr, buf.data() + buf.size());
        assert(decoded == v);
        assert(ptr == buf.data() + buf.size());
    }
}

static void test_doclist_roundtrip() {
    // Includes doc_id = 0, delta = 1, large gap (>16384), and max 13-bit pos (8191)
    Doclist original = {
        {0,     {0x0000, 0x1FFF}},
        {1,     {0x2005}},
        {25000, {0x400A, 0x6010, 0x81FF}},
        {99999, {0xA001}}
    };

    auto encoded = encode_doclist(original);
    auto decoded = decode_doclist(encoded.data(), encoded.size());
    assert(decoded == original);
}

static void test_empty_doclist() {
    Doclist empty;
    auto encoded = encode_doclist(empty);
    assert(encoded.empty());

    auto decoded = decode_doclist(nullptr, 0);
    assert(decoded.empty());
}

static void test_error_cases() {
    // 1. Unsorted doclist must throw on encode
    bool threw = false;
    try {
        Doclist unsorted = {{10, {1}}, {5, {2}}};
        (void)encode_doclist(unsorted);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    assert(threw);

    // 2. Truncated hit list must throw on decode
    Doclist valid = {{42, {0x1234, 0x5678}}};
    auto encoded = encode_doclist(valid);
    encoded.pop_back(); // chop 1 byte off the last hit

    threw = false;
    try {
        (void)decode_doclist(encoded.data(), encoded.size());
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

int main() {
    test_varint_boundaries();
    test_doclist_roundtrip();
    test_empty_doclist();
    test_error_cases();
    std::cout << "All barrel_codec tests passed.\n";
    return 0;
}
