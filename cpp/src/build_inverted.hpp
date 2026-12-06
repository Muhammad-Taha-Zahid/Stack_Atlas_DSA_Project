#pragma once

#include <cstdint>
#include <string>

#include "barrels.hpp"
#include "forward_index.hpp"
#include "lexicon.hpp"

// pass 3: invert the forward barrels into inverted barrels given by barrelMap.
// every inverted barrel k gets two tiers in outDir: full_KK.bin/.idx (all hits) and
// short_KK.bin/.idx (title and tag hits only). barrelID, offset, length, shortOffset
// and shortLength are filled in the lexicon.
// returns how many words got a full posting list.
std::uint32_t buildInvertedIndex(const ForwardIndex& forward, Lexicon& lexicon,
                                 const BarrelMap& barrelMap, const std::string& outDir);
