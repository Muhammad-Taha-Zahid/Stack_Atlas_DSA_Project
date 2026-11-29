// hits.hpp - pack a field type and a word position into one 2-byte hit.
//
// Owner : Muhammad Taha Zahid (552980)
// Input : a Field (see field.hpp) and the position of the word inside that field
// Output: a 16-bit hit
//         bit 15 14 13 | 12 ................ 0
//            field (3) |   position (13)
// Why   : the field sits in the top bits, so sorting hits as plain numbers
//         groups them by field first and then by position.
//         Positions above 8191 are capped to 8191 (they cannot spill into the field bits).
//         The position is the token index inside its field, starting at 0.
// Complexity: O(1)
#pragma once
#include <cstdint>

#include "field.hpp"

using Hit = std::uint16_t;

constexpr int kPositionBits = 13;
constexpr std::uint32_t kMaxPosition = 8191;   // 2^13 - 1

Hit packHit(Field field, std::uint32_t position);
Field hitField(Hit hit);
std::uint32_t hitPosition(Hit hit);
