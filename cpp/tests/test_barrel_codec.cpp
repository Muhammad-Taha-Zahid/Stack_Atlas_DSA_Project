#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

#include "../src/barrel_codec.hpp"

using namespace stackatlas;

TEST(BarrelCodecTest, VarintBoundaries) {
    const std::vector<uint32_t> values = {
        0, 1, 127, 128, 16383, 16384, 2097151, 2097152,
        100000, std::numeric_limits<uint32_t>::max()
    };

    for (uint32_t v : values) {
        std::vector<uint8_t> buf;
        encode_varint(v, buf);
        const uint8_t* ptr = buf.data();
        uint32_t decoded = decode_varint(ptr, buf.data() + buf.size());
        EXPECT_EQ(decoded, v);
        EXPECT_EQ(ptr, buf.data() + buf.size());
    }
}

TEST(BarrelCodecTest, DoclistRoundtrip) {
    // Includes doc_id = 0, delta = 1, large gap (>16384), and max 13-bit pos (8191)
    Doclist original = {
        {0,     {0x0000, 0x1FFF}},
        {1,     {0x2005}},
        {25000, {0x400A, 0x6010, 0x81FF}},
        {99999, {0xA001}}
    };

    auto encoded = encode_doclist(original);
    auto decoded = decode_doclist(encoded.data(), encoded.size());
    EXPECT_EQ(decoded, original);
}

TEST(BarrelCodecTest, EmptyDoclist) {
    Doclist empty;
    auto encoded = encode_doclist(empty);
    EXPECT_TRUE(encoded.empty());

    auto decoded = decode_doclist(nullptr, 0);
    EXPECT_TRUE(decoded.empty());
}

TEST(BarrelCodecTest, ErrorCases) {
    // 1. Unsorted doclist must throw on encode
    Doclist unsorted = {{10, {1}}, {5, {2}}};
    EXPECT_THROW((void)encode_doclist(unsorted), std::invalid_argument);

    // 2. Truncated hit list must throw on decode
    Doclist valid = {{42, {0x1234, 0x5678}}};
    auto encoded = encode_doclist(valid);
    encoded.pop_back();  // chop 1 byte off the last hit
    EXPECT_THROW((void)decode_doclist(encoded.data(), encoded.size()), std::runtime_error);
}
