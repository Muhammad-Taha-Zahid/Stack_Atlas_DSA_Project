#include "search.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>

#include "hits.hpp"
#include "tokenizer.hpp"

namespace {
std::vector<std::uint32_t> positionsInField(const std::vector<Hit>& hits, Field target) {
    std::vector<std::uint32_t> positions;
    for (Hit hit : hits) {
        Field f = hitField(hit);
        if (f == target) {
            std::uint32_t pos = hitPosition(hit);
            if (pos < kMaxPosition) {
                positions.push_back(pos);
            }
        } else if (static_cast<int>(f) > static_cast<int>(target)) {
            break;
        }
    }
    return positions;
}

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

void mergePostingListsInPlace(PostingList& dst, const PostingList& src) {
    if (src.empty()) return;
    if (dst.empty()) {
        dst = src;
        return;
    }
    PostingList merged;
    merged.reserve(dst.size() + src.size());
    std::size_t i = 0, j = 0;
    while (i < dst.size() && j < src.size()) {
        if (dst[i].docID < src[j].docID) {
            merged.push_back(std::move(dst[i++]));
        } else if (src[j].docID < dst[i].docID) {
            merged.push_back(src[j++]);
        } else {
            merged.push_back(src[j++]);
            ++i;
        }
    }
    while (i < dst.size()) merged.push_back(std::move(dst[i++]));
    while (j < src.size()) merged.push_back(src[j++]);
    dst = std::move(merged);
}
}  // namespace

SearchEngine::SearchEngine(const Lexicon& lexicon, const std::string& indexDir,
                           ScoreWeights weights, std::size_t minDocs,
                           const DeltaBarrel* delta)
    : lexicon_(lexicon),
      indexDir_(indexDir),
      weights_(weights),
      minDocs_(minDocs),
      delta_(delta),
      docStore_(std::make_shared<DocStore>(indexDir)) {
    if (docStore_->isOpen() && docStore_->size() > 0) {
        corpusSize_ = static_cast<std::uint32_t>(docStore_->size());
        referenceYear_ = std::max<std::uint16_t>(2008, docStore_->maxCreationYear());
    } else {
        std::uint32_t maxDf = 1;
        for (std::uint32_t id = 0; id < lexicon_.size(); ++id) {
            maxDf = std::max(maxDf, lexicon_.info(id).docFreq);
        }
        corpusSize_ = maxDf;
    }
}

void SearchEngine::reloadMetadata() {
    auto freshStore = std::make_shared<DocStore>(indexDir_);
    std::unique_lock lock(metaMutex_);
    docStore_ = std::move(freshStore);
    if (docStore_->isOpen() && docStore_->size() > 0) {
        corpusSize_ = static_cast<std::uint32_t>(docStore_->size());
        referenceYear_ = std::max<std::uint16_t>(referenceYear_, docStore_->maxCreationYear());
    }
}

std::optional<DocMeta> SearchEngine::lookupMeta(std::uint32_t docID) const {
    if (delta_) {
        auto dMeta = delta_->getMeta(docID);
        if (dMeta) return dMeta;
    }
    std::shared_ptr<DocStore> store;
    {
        std::shared_lock lock(metaMutex_);
        store = docStore_;
    }
    if (store) {
        return store->get(docID);
    }
    return std::nullopt;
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
    std::uint32_t df = 0;
    if (wordID != Lexicon::kNotFound) {
        df = lexicon_.info(wordID).docFreq;
    }
    if (delta_) {
        df += delta_->deltaDocFreq(word);
    }
    df = std::max<std::uint32_t>(1, df);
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

double SearchEngine::metadataMultiplier(const DocMeta& meta) const {
    double mult = 1.0;

    // 1. StackExchange post score (logarithmic scaling for positive scores)
    if (meta.score > 0 && weights_.scoreWeight > 0.0) {
        mult += weights_.scoreWeight * std::log(1.0 + static_cast<double>(meta.score));
    }

    // 2. View count popularity (log10 scaling)
    if (meta.viewCount > 0 && weights_.viewsWeight > 0.0) {
        mult += weights_.viewsWeight * std::log10(1.0 + static_cast<double>(meta.viewCount));
    }

    // 3. Accepted answer signal
    if (meta.hasAccepted && weights_.acceptedAnswerBonus > 0.0) {
        mult += weights_.acceptedAnswerBonus;
    }

    // 4. Freshness / creation date boost
    if (meta.creationYear > 0 && weights_.recencyWeight > 0.0) {
        double ageYears = (meta.creationYear >= referenceYear_)
                              ? 0.0
                              : static_cast<double>(referenceYear_ - meta.creationYear);
        mult += weights_.recencyWeight / (1.0 + ageYears);
    }

    return mult;
}

double SearchEngine::scoreDocument(const std::vector<const Posting*>& matchedPostings,
                                   const std::vector<double>& idfs,
                                   std::size_t totalQueryTerms) const {
    double rawScore = 0.0;
    std::size_t matchedTerms = 0;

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

    if (matchedTerms > 1) {
        for (std::size_t i = 0; i < matchedPostings.size(); ++i) {
            if (!matchedPostings[i]) continue;
            for (std::size_t j = i + 1; j < matchedPostings.size(); ++j) {
                if (!matchedPostings[j]) continue;
                rawScore += proximityScore(*matchedPostings[i], *matchedPostings[j]);
            }
        }
    }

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

    std::vector<std::size_t> cursors(numTerms, 0);
    std::vector<const Posting*> matched(numTerms, nullptr);
    std::vector<SearchResult> candidates;

    while (true) {
        std::uint32_t minDoc = std::numeric_limits<std::uint32_t>::max();
        bool anyActive = false;

        for (std::size_t i = 0; i < numTerms; ++i) {
            if (cursors[i] < queryLists.lists[i].size()) {
                anyActive = true;
                minDoc = std::min(minDoc, queryLists.lists[i][cursors[i]].docID);
            }
        }
        if (!anyActive) break;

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

    // Pre-sort by text score and refine top pool (up to max(topK * 8, 64)) with DocStore metadata
    // so score, views, accepted answer, and date influence final ranking without seeking all 100k docs.
    std::size_t poolSize = std::min<std::size_t>(candidates.size(), std::max<std::size_t>(topK * 8, 64));
    std::partial_sort(candidates.begin(), candidates.begin() + poolSize, candidates.end(),
                      [](const SearchResult& a, const SearchResult& b) {
                          if (a.score != b.score) return a.score > b.score;
                          return a.docID < b.docID;
                      });
    candidates.resize(poolSize);

    for (SearchResult& item : candidates) {
        std::optional<DocMeta> meta = lookupMeta(item.docID);
        if (meta) {
            item.score *= metadataMultiplier(*meta);
            item.site = std::move(meta->site);
            item.postScore = meta->score;
            item.viewCount = meta->viewCount;
            item.hasAccepted = meta->hasAccepted;
            item.creationDate = std::move(meta->creationDate);
            item.title = std::move(meta->title);
            item.tags = std::move(meta->tags);
            item.snippet = std::move(meta->snippet);
        }
    }

    std::size_t finalLimit = std::min(topK, candidates.size());
    std::partial_sort(candidates.begin(), candidates.begin() + finalLimit, candidates.end(),
                      [](const SearchResult& a, const SearchResult& b) {
                          if (a.score != b.score) return a.score > b.score;
                          return a.docID < b.docID;
                      });
    candidates.resize(finalLimit);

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

    if (delta_) {
        std::vector<PostingList> deltaFull = delta_->queryPostings(tokens, Tier::Full);
        bool hasAnyDelta = false;
        for (const auto& pl : deltaFull) {
            if (!pl.empty()) {
                hasAnyDelta = true;
                break;
            }
        }

        if (hasAnyDelta) {
            // Map disk-loaded words by name so we can merge delta postings into existing lists
            // and append words that only exist in the delta barrel so far.
            std::unordered_map<std::string, std::size_t> posByWord;
            for (std::size_t i = 0; i < loaded.words.size(); ++i) {
                posByWord[loaded.words[i]] = i;
            }

            std::vector<PostingList> deltaTierLists =
                (loaded.tier == Tier::Short) ? delta_->queryPostings(tokens, Tier::Short)
                                             : deltaFull;

            for (std::size_t t = 0; t < tokens.size(); ++t) {
                const PostingList& dList = deltaTierLists[t];
                if (dList.empty()) continue;

                auto it = posByWord.find(tokens[t]);
                if (it != posByWord.end()) {
                    mergePostingListsInPlace(loaded.lists[it->second], dList);
                } else {
                    posByWord[tokens[t]] = loaded.words.size();
                    loaded.words.push_back(tokens[t]);
                    loaded.lists.push_back(dList);
                }
            }

            // If Short tier still has fewer than minDocs_ common documents and disk wasn't upgraded yet,
            // fall back to Full tier across disk + delta.
            if (loaded.tier == Tier::Short && countCommonDocs(loaded.lists) < minDocs_) {
                QueryLists fullDisk = loader.load(tokens);
                // Re-query Full tier directly if loader stayed in Short because disk had >= minDocs_
                loaded.tier = Tier::Full;
                loaded.words.clear();
                loaded.lists.clear();
                posByWord.clear();

                BarrelLoader fullLoader(lexicon_, indexDir_, std::numeric_limits<std::size_t>::max());
                QueryLists forcedFull = fullLoader.load(tokens);
                loaded = std::move(forcedFull);
                loaded.tier = Tier::Full;

                for (std::size_t i = 0; i < loaded.words.size(); ++i) {
                    posByWord[loaded.words[i]] = i;
                }
                for (std::size_t t = 0; t < tokens.size(); ++t) {
                    if (deltaFull[t].empty()) continue;
                    auto it = posByWord.find(tokens[t]);
                    if (it != posByWord.end()) {
                        mergePostingListsInPlace(loaded.lists[it->second], deltaFull[t]);
                    } else {
                        posByWord[tokens[t]] = loaded.words.size();
                        loaded.words.push_back(tokens[t]);
                        loaded.lists.push_back(deltaFull[t]);
                    }
                }
            }

            loaded.commonDocs = countCommonDocs(loaded.lists);
        }
    }

    return rank(loaded, loader.stats(), topK, requireAllTerms);
}
