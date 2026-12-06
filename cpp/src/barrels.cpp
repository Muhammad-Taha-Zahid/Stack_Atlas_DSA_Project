// barrels.cpp - see barrels.hpp. Owner: Uswa Fatima (575207)
#include "barrels.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace {
// sums docFreq of words [first, end) to get a barrel's posting count
std::uint64_t sumPostings(const Lexicon& lex, std::uint32_t first, std::uint32_t end) {
    std::uint64_t sum = 0;
    for (std::uint32_t id = first; id < end; ++id) sum += lex.info(id).docFreq;
    return sum;
}
}  // namespace

BarrelMap BarrelMap::balanced(const Lexicon& lexicon, int numBarrels) {
    if (numBarrels < 1) throw std::invalid_argument("numBarrels must be at least 1");
    const std::uint32_t V = lexicon.size();
    std::uint64_t remaining = sumPostings(lexicon, 0, V);

    BarrelMap map;
    std::uint32_t next = 0;                  // first word not placed yet
    for (int b = 0; b < numBarrels; ++b) {
        map.first_.push_back(next);
        int barrelsLeft = numBarrels - b;
        // target is recomputed for every barrel: if one very common word made an earlier
        // barrel too big, the remaining postings are spread evenly over the barrels left
        std::uint64_t target = (remaining + barrelsLeft - 1) / barrelsLeft;   // ceil
        std::uint64_t sum = 0;
        // leave at least one word for each later barrel, so no barrel is empty when V >= B
        std::uint32_t mustLeave = static_cast<std::uint32_t>(barrelsLeft - 1);
        while (next < V && (V - next) > mustLeave && (sum == 0 || sum < target)) {
            sum += lexicon.info(next).docFreq;
            ++next;
        }
        if (b == numBarrels - 1) {           // the last barrel takes everything left
            sum += sumPostings(lexicon, next, V);
            next = V;
        }
        map.postings_.push_back(sum);
        remaining -= sum;
    }
    map.first_.push_back(V);
    return map;
}

BarrelMap BarrelMap::equalRanges(const Lexicon& lexicon, int numBarrels) {
    if (numBarrels < 1) throw std::invalid_argument("numBarrels must be at least 1");
    const std::uint32_t V = lexicon.size();
    std::uint32_t width = (V + numBarrels - 1) / numBarrels;   // W = ceil(V / B), as in D2
    if (width < 1) width = 1;
    BarrelMap map;
    for (int b = 0; b <= numBarrels; ++b)
        map.first_.push_back(std::min<std::uint32_t>(static_cast<std::uint32_t>(b) * width, V));
    for (int b = 0; b < numBarrels; ++b)
        map.postings_.push_back(sumPostings(lexicon, map.first_[b], map.first_[b + 1]));
    return map;
}

int BarrelMap::barrelOf(std::uint32_t wordID) const {
    if (first_.empty() || wordID >= first_.back()) return -1;
    // the last boundary that is <= wordID; empty barrels are skipped automatically
    auto it = std::upper_bound(first_.begin(), first_.end(), wordID);
    return static_cast<int>(it - first_.begin()) - 1;
}

std::uint64_t BarrelMap::largestBarrel() const {
    return postings_.empty() ? 0 : *std::max_element(postings_.begin(), postings_.end());
}

void BarrelMap::assignTo(Lexicon& lexicon) const {
    for (int b = 0; b < numBarrels(); ++b)
        for (std::uint32_t id = firstWord(b); id < endWord(b); ++id)
            lexicon.info(id).barrelID = static_cast<std::uint32_t>(b);
}

void BarrelMap::save(const std::string& path) const {
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("cannot write " + path);
    out << "# barrelID\tfirstWordID\tendWordID\tnumWords\tpostings\n";
    for (int b = 0; b < numBarrels(); ++b)
        out << b << '\t' << firstWord(b) << '\t' << endWord(b) << '\t'
            << endWord(b) - firstWord(b) << '\t' << postings(b) << '\n';
}

void BarrelMap::load(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    first_.clear();
    postings_.clear();
    std::string line;
    std::uint32_t end = 0;                   // end of the previous barrel, starts at wordID 0
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;   // header / blank
        std::istringstream fields(line);
        int barrel = 0;
        std::uint32_t first = 0, numWords = 0;
        std::uint64_t postings = 0;
        std::uint32_t previousEnd = end;
        fields >> barrel >> first >> end >> numWords >> postings;
        // barrels must be listed in order and touch each other (no gap, no overlap)
        if (!fields || barrel != numBarrels() || first != previousEnd || end < first)
            throw std::runtime_error("barrels.txt is broken at barrel " + std::to_string(barrel));
        first_.push_back(first);
        postings_.push_back(postings);
    }
    if (!first_.empty()) first_.push_back(end);
}
