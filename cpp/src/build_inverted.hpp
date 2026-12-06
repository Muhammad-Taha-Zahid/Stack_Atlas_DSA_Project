#pragma once

#include <cstdint>
#include <string>

#include "barrels.hpp"
#include "forward_index.hpp"
#include "lexicon.hpp"

// pass 3: invert the words of every balanced barrel, write a full tier and a short tier
// for each one, and fill barrelID, offset, length, shortOffset, shortLength in the lexicon.
// returns how many words got a posting list.
std::uint32_t buildInvertedIndex(const ForwardIndex& forward, Lexicon& lexicon,
                                 const BarrelMap& barrelMap, const std::string& outDir);