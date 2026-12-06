#pragma once

#include <cstdint>
#include <string>

#include "forward_index.hpp"
#include "lexicon.hpp"

// pass 3: invert every forward barrel and fill barrelID, offset, length in the lexicon.
// returns how many words got a posting list.
std::uint32_t buildInvertedIndex(const ForwardIndex& forward, Lexicon& lexicon,
                                 const std::string& outDir);