#include "search.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "hits.hpp"
#include "tokenizer.hpp"

namespace {
// Extracts sorted positions belonging to a single Field from a sorted Hit vector.
std::vector<std::uint32_t> positionsInField(const std::vector<Hit>& hits, Field target) {
    std::vector<std::uint32_t> positions;
    for (Hit hit : hits) {
        Field f = hitField(hit);
        if (f == target) {
            std::uint32_t pos = hitPosition(hit);
            if (pos < kMaxPosition) {  // ignore saturated 8191 cap for distance math
                positions.push_back(pos);
            }
        } else if (static_cast<int>(f) > static_cast<int>(target)) {
            break;  // hits are sorted by Field in top 3 bits
        }
    }
    return positions;
}

// Two-pointer minimum absolute difference between two sorted position vectors.
std::uint32_t minPositionDistance(const std::vector<std::uint32_t>& a,
                                  const std::vector<std::uint32_t>& b) {
    std::size_t i = 0;
    std::size_t j = 0;
    std::uint32_t best = std::numeric_limits<std::uint32_t>::max();

    while (i < a.size() && j < b.size()) {
        std::uint32_t diff = (a[i] >= b[j]) ? (a[i] - b[j]) : (b[j] - a[i]);
        if (diff > 0 && diff < best) {
            best = diff;
            if (best == 1) return 1;
        }
        if (a[i] < b[j]) {
            ++i;
        } else {
            ++j;
        }
    }
    return best;
}
}  // namespace

SearchEngine::SearchEngine(const Lexicon& lexicon, const std::string& indexDir,
                           ScoreWeights weights, std::size_t minDocs)
    : lexicon_(lexicon),
      indexDir_(indexDir),
      weights_(weights),
      minDocs_(minDocs),
      docStore_(indexDir) {
    if (docStore_.isOpen() && docStore_.size() > 0) {
        corpusSize_ = static_cast<std::uint32_t>(docStore_.size());
    } else {
        std::uint32_t maxDf = 1;
        for (std::uint32_t id = 0; id < lexicon_.size(); ++id) {
            maxDf = std::max(maxDf, lexicon_.info(id).docFreq);
        }
        corpusSize_ = maxDf;
    }
}

double SearchEngine::fieldWeight(Field field) const {
    int idx = static_cast<int>(field);
    if (idx >= 0 && idx < kNumFields) {
        return weights_.fieldWeights[idx];
    }
    return 1.0;
}

double SearchEngine::termIdf(const std::string& word) const {
    std::uint32_t wordID = lexicon_.find(word);
    std::uint32_t df = 1;
    if (wordID != Lexicon::kNotFound) {
        df = std::max<std::uint32_t>(1, lexicon_.info(wordID).docFreq);
    }
    double n = static_cast<double>(std::max(corpusSize_, df));
    return 1.0 + std::log(1.0 + n / static_cast<double>(df));
}

double SearchEngine::proximityScore(const Posting& a, const Posting& b) const {
    double bonus = 0.0;

    for (int f = 0; f < kNumFields; ++f) {
        Field field = static_cast<Field>(f);
        std::vector<std::uint32_t> posA = positionsInField(a.hits, field);
        if (posA.empty()) continue;

        std::vector<std::uint32_t> posB = positionsInField(b.hits, field);
        if (posB.empty()) continue;

        std::uint32_t dist = minPositionDistance(posA, posB);
        double fw = fieldWeight(field);

        if (dist == 1) {
            bonus += weights_.adjacentProximityBonus * fw;
        } else if (dist <= 5) {
            bonus += (weights_.nearProximityBonus / static_cast<double>(dist)) * fw;
        } else if (dist <= 15) {
            bonus += (weights_.windowProximityBonus / static_cast<double>(dist)) * fw;
        }
    }

    return bonus;
}

double SearchEngine::scoreDocument(const std::vector<const Posting*>& matchedPostings,
                                   const std::vector<double>& idfs,
                                   std::size_t totalQueryTerms) const {
    double rawScore = 0.0;
    std::size_t matchedTerms = 0;

    // 1. Field-weighted TF + IDF + early-position boost for each matched query term
    for (std::size_t t = 0; t < matchedPostings.size(); ++t) {
        const Posting* posting = matchedPostings[t];
        if (!posting || posting->hits.empty()) continue;

        ++matchedTerms;

        std::array<std::uint32_t, kNumFields> fieldCounts{};
        std::array<std::uint32_t, kNumFields> firstPos{};
        firstPos.fill(kMaxPosition);

        for (Hit hit : posting->hits) {
            int f = static_cast<int>(hitField(hit));
            if (f >= 0 && f < kNumFields) {
                fieldCounts[f]++;
                firstPos[f] = std::min(firstPos[f], hitPosition(hit));
            }
        }

        double termScore = 0.0;
        for (int f = 0; f < kNumFields; ++f) {
            if (fieldCounts[f] == 0) continue;
            double fw = weights_.fieldWeights[f];
            double tf = 1.0 + std::log(static_cast<double>(fieldCounts[f]));
            double posBoost = weights_.earlyPositionBonus /
                              (1.0 + static_cast<double>(firstPos[f]));
            termScore += fw * tf + posBoost;
        }

        rawScore += termScore * idfs[t];
    }

    if (matchedTerms == 0) {
        return 0.0;
    }

    // 2. Pairwise same-field proximity bonus across matched query terms
    if (matchedTerms > 1) {
        for (std::size_t i = 0; i < matchedPostings.size(); ++i) {
            if (!matchedPostings[i]) continue;
            for (std::size_t j = i + 1; j < matchedPostings.size(); ++j) {
                if (!matchedPostings[j]) continue;
                rawScore += proximityScore(*matchedPostings[i], *matchedPostings[j]);
            }
        }
    }

    // 3. Query coverage multiplier so documents matching all terms outrank partial matches
    double coverage =
        static_cast<double>(matchedTerms) / static_cast<double>(std::max<std::size_t>(1, totalQueryTerms));
    return rawScore * (coverage * coverage);
}

SearchResponse SearchEngine::rank(const QueryLists& queryLists, const LoadStats& stats,
                                  std::size_t topK, bool requireAllTerms) const {
    SearchResponse response;
    response.queryWords = queryLists.words;
    response.tierUsed = queryLists.tier;
    response.loadStats = stats;

    const std::size_t numTerms = queryLists.lists.size();
    if (numTerms == 0 || topK == 0) {
        return response;
    }

    std::vector<double> idfs(numTerms);
    for (std::size_t i = 0; i < numTerms; ++i) {
        idfs[i] = termIdf(queryLists.words[i]);
    }

    // K-way merge over sorted posting lists
    std::vector<std::size_t> cursors(numTerms, 0);
    std::vector<const Posting*> matched(numTerms, nullptr);
    std::vector<SearchResult> candidates;

    while (true) {
        std::uint32_t minDoc = std::numeric_limits<std::uint32_t>::max();
        bool anyActive = false;

        for (std::size_t i = 0; i < numTerms; ++i) {
            if (cursors[i] < queryLists.lists[i].size()) {
                minDoc = std::min(minDoc, queryLists.lists[i][cursors[i]].docID);
                anyActive = true;
            }
        }

        if (!anyActive) {
            break;
        }

        std::size_t matchCount = 0;
        for (std::size_t i = 0; i < numTerms; ++i) {
            if (cursors[i] < queryLists.lists[i].size() &&
                queryLists.lists[i][cursors[i]].docID == minDoc) {
                matched[i] = &queryLists.lists[i][cursors[i]];
                ++cursors[i];
                ++matchCount;
            } else {
                matched[i] = nullptr;
            }
        }

        if (requireAllTerms && matchCount < numTerms) {
            continue;
        }

        double docScore = scoreDocument(matched, idfs, numTerms);
        SearchResult item;
        item.docID = minDoc;
        item.score = docScore;
        item.matchedTerms = matchCount;
        candidates.push_back(std::move(item));
    }

    response.totalCandidates = candidates.size();

    std::size_t limit = std::min(topK, candidates.size());
    std::partial_sort(candidates.begin(), candidates.begin() + limit, candidates.end(),
                      [](const SearchResult& a, const SearchResult& b) {
                          if (a.score != b.score) return a.score > b.score;
                          return a.docID < b.docID;
                      });
    candidates.resize(limit);

    for (SearchResult& item : candidates) {
        std::optional<DocMeta> meta = docStore_.get(item.docID);
        if (meta) {
            item.title = std::move(meta->title);
            item.tags = std::move(meta->tags);
            item.snippet = std::move(meta->snippet);
        }
    }

    response.results = std::move(candidates);
    return response;
}

SearchResponse SearchEngine::search(const std::string& rawQuery, std::size_t topK,
                                    bool requireAllTerms) const {
    std::vector<std::string> tokens = tokenize(rawQuery);
    if (tokens.empty()) {
        return SearchResponse{};
    }

    BarrelLoader loader(lexicon_, indexDir_, minDocs_);
    QueryLists loaded = loader.load(tokens);
    return rank(loaded, loader.stats(), topK, requireAllTerms);
}
