// search.hpp - query ranking and retrieval engine over BarrelLoader + DeltaBarrel posting lists.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

#include "barrel_loader.hpp"
#include "delta_barrel.hpp"
#include "doc_store.hpp"
#include "field.hpp"
#include "lexicon.hpp"

struct ScoreWeights {
    double fieldWeights[kNumFields] = {
        5.0,  // Field::Title
        4.0,  // Field::Tag
        2.0,  // Field::Question
        1.5,  // Field::Answer
        1.0   // Field::Code
    };
    double adjacentProximityBonus = 3.0;  // distance == 1 in same field
    double nearProximityBonus = 2.0;      // scaled by 1/distance for 2 <= distance <= 5
    double windowProximityBonus = 1.0;    // scaled by 1/distance for 6 <= distance <= 15
    double earlyPositionBonus = 0.25;     // boost for hits near start of a field

    // Document-quality & freshness signals (score, views, accepted answer, date)
    double scoreWeight = 0.15;            // multiplier * log(1 + max(0, score))
    double viewsWeight = 0.08;            // multiplier * log10(1 + max(0, viewCount))
    double acceptedAnswerBonus = 0.25;    // +25% boost when thread has an accepted answer
    double recencyWeight = 0.20;          // up to +20% boost for recent creationDate
};

struct SearchResult {
    std::uint32_t docID = 0;
    double score = 0.0;
    std::size_t matchedTerms = 0;
    std::string site;
    std::int32_t postScore = 0;
    std::int32_t viewCount = 0;
    bool hasAccepted = false;
    std::string creationDate;
    std::string title;
    std::string tags;
    std::string snippet;
};

struct SearchResponse {
    std::vector<std::string> queryWords;
    Tier tierUsed = Tier::Short;
    std::size_t totalCandidates = 0;
    LoadStats loadStats;
    std::vector<SearchResult> results;
};

class SearchEngine {
public:
    SearchEngine(const Lexicon& lexicon, const std::string& indexDir,
                 ScoreWeights weights = ScoreWeights{}, std::size_t minDocs = 10,
                 const DeltaBarrel* delta = nullptr);

    // Reloads DocStore from disk after an asynchronous DeltaBarrel merge completes.
    void reloadMetadata();

    // Tokenizes rawQuery, loads needed barrel blocks via BarrelLoader + DeltaBarrel,
    // merges/intersects sorted posting lists, scores candidate documents (including score,
    // views, accepted answer, and date), and resolves topK metadata.
    SearchResponse search(const std::string& rawQuery, std::size_t topK = 10,
                          bool requireAllTerms = false) const;

    // Directly ranks pre-loaded QueryLists (useful for unit testing scoring independently).
    SearchResponse rank(const QueryLists& queryLists, const LoadStats& stats,
                        std::size_t topK = 10, bool requireAllTerms = false) const;

private:
    double fieldWeight(Field field) const;
    double termIdf(const std::string& word) const;
    double scoreDocument(const std::vector<const Posting*>& matchedPostings,
                         const std::vector<double>& idfs,
                         std::size_t totalQueryTerms) const;
    double metadataMultiplier(const DocMeta& meta) const;
    double proximityScore(const Posting& a, const Posting& b) const;
    std::optional<DocMeta> lookupMeta(std::uint32_t docID) const;

    const Lexicon& lexicon_;
    std::string indexDir_;
    ScoreWeights weights_;
    std::size_t minDocs_;
    const DeltaBarrel* delta_ = nullptr;

    mutable std::shared_mutex metaMutex_;
    std::shared_ptr<DocStore> docStore_;
    std::uint32_t corpusSize_ = 1;
    std::uint16_t referenceYear_ = 2026;
};
