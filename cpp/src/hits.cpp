// hits.cpp - see hits.hpp. Owner: Muhammad Taha Zahid (552980)
#include "hits.hpp"

Hit packHit(Field field, std::uint32_t position) {
    // cap long positions so they never overflow into the field bits
    if (position > kMaxPosition) position = kMaxPosition;
    return static_cast<Hit>((static_cast<std::uint32_t>(field) << kPositionBits) | position);
}

Field hitField(Hit hit) {
    return static_cast<Field>(hit >> kPositionBits);    // top 3 bits
}

std::uint32_t hitPosition(Hit hit) {
    return hit & kMaxPosition;                          // low 13 bits
}
