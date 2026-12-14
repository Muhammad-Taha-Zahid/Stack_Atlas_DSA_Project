// delta_barrel.hpp - non-blocking in-memory delta barrel with JSON, TXT, and manual ingestion
//                    and background disk barrel merging.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "doc_store.hpp"
#include "field.hpp"
#include "inverted_index.hpp"
#include "lexicon.hpp"
#include "tiers.hpp"

struct RawDocumentInput {
    std::string site = "manual";
    std::int32_t score = 0;
    std::int32_t viewCount = 0;
    std::int32_t answerCount = 0;
    bool hasAccepted = false;
    std::string creationDate = "2026-12-14T00:00:00.000";
    std::string title;
    std::string tags;
    std::string question;
    std::string answer;
    std::string code;
};

struct DeltaStats {
    std::size_t activeDocs = 0;
    std::size_t frozenDocs = 0;
    std::size_t totalIngested = 0;
    std::size_t mergesCompleted = 0;
    bool mergeInProgress = false;
};

class DeltaBarrel {
public:
    DeltaBarrel(std::string indexDir, std::uint32_t startingNextDocID);
    ~DeltaBarrel();

    // Manual single-document ingestion into the in-memory delta barrel. Returns assigned docID.
    std::uint32_t ingestDocument(const RawDocumentInput& doc);

    // Batch ingestion from a JSON file (supports a single JSON object or an array of objects).
    std::vector<std::uint32_t> ingestJsonFile(const std::string& jsonPath);

    // Ingestion from a plain text file (.txt / .md). First non-empty line -> title, rest -> question.
    std::uint32_t ingestTextFile(const std::string& txtPath,
                                 const std::string& customTitle = "",
                                 const std::string& tags = "plaintext");

    // Non-blocking read for search queries: gathers sorted delta postings for each query token
    // across both active and currently-merging frozen delta snapshots.
    std::vector<PostingList> queryPostings(const std::vector<std::string>& tokens, Tier tier) const;

    // Non-blocking metadata lookup for documents still residing in the delta barrel.
    std::optional<DocMeta> getMeta(std::uint32_t docID) const;

    // Approximate document frequency contribution from delta snapshots for IDF estimation.
    std::uint32_t deltaDocFreq(const std::string& word) const;

    // Launches an asynchronous background merge into on-disk barrels without blocking searches.
    // Optional callback runs right after the atomic disk swap so callers can reload Lexicon/DocStore.
    bool triggerAsyncMerge(std::function<void()> onMerged = nullptr);

    // Blocks until any in-flight background merge completes.
    void waitForMerge();

    DeltaStats stats() const;

private:
    struct Snapshot {
        std::unordered_map<std::string, PostingList> fullPostings;
        std::unordered_map<std::string, PostingList> shortPostings;
        std::unordered_map<std::uint32_t, DocMeta> docs;
    };

    void appendToSnapshot(Snapshot& snap, std::uint32_t docID, const RawDocumentInput& input);
    void mergeSnapshotToDisk(std::shared_ptr<Snapshot> snap);

    std::string indexDir_;
    std::atomic<std::uint32_t> nextDocID_;
    std::atomic<std::size_t> totalIngested_{0};
    std::atomic<std::size_t> mergesCompleted_{0};
    std::atomic<bool> mergeInProgress_{false};

    mutable std::shared_mutex rwMutex_;
    std::shared_ptr<Snapshot> active_;
    std::shared_ptr<Snapshot> frozen_;

    std::mutex mergeFutureMutex_;
    std::future<void> mergeFuture_;
};
