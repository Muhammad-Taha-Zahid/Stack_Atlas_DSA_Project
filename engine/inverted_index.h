// inverted_index.h - builds the inverted index from the forward index and
// splits it into BARRELS.
//
// Owner: Member 2 - Muhammad Saad Murtaza
//
//     inverted index:  word ID  ->  posting list (documents that contain the word)
//
// Why barrels?  The whole inverted index is too big to load for every query.
// So, like the Google paper, we cut it into NUM_BARRELS files by word-ID range:
//
//     barrel 0: word IDs     0 ..   122
//     barrel 1: word IDs   123 ..   540      (ranges are chosen so that every
//     ...                                     barrel holds about the same amount
//     barrel 63: word IDs 91000 .. end        of data - see choose_boundaries)
//
// A query only opens the barrels that hold its words, and inside a barrel
// it reads only the bytes of those words (barrels.h).
//
// How we build it without running out of memory (3 steps):
//     1. choose_boundaries : decide the word-ID range of every barrel
//     2. partition         : read the forward index ONCE and copy every
//                            (word, document) entry into the bucket file of
//                            its barrel
//     3. build each barrel : load one bucket, group entries by word, write the
//                            barrel file. Only one barrel is in memory at a time.
//
// Because the forward index is in doc-ID order, every posting list comes out
// already sorted by doc ID - no sorting of documents is needed.
//
// Files written (inside index/barrels/):
//     manifest.json       barrel boundaries + how many documents are indexed
//     barrel_007.bin      posting lists of the words in barrel 7, one after another
//     barrel_007.dir      the barrel's directory: for each word ID in the range,
//                         (byte offset, byte length) of its posting list, or (0, 0)
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../config.h"
#include "binary_io.h"
#include "forward_index.h"
#include "json.h"
#include "lexicon.h"
#include "postings.h"

const size_t FLUSH_SIZE = 1000000;   // numbers buffered per bucket before writing to disk

// A list of (temporary file, final file) pairs, swapped in by commit_files().
typedef std::vector<std::pair<std::string, std::string>> FileSwaps;

// "index", 7, "bin" -> "index/barrels/barrel_007.bin"
inline std::string barrel_path(const std::string& index_dir, int barrel_no, const std::string& extension) {
    char name[64];
    snprintf(name, sizeof name, "barrel_%03d.%s", barrel_no, extension.c_str());
    return join_path(join_path(index_dir, BARRELS_DIR), name);
}

inline std::string manifest_path(const std::string& index_dir) {
    return join_path(join_path(index_dir, BARRELS_DIR), "manifest.json");
}

// manifest.json holds: num_barrels, boundaries, indexed_docs, vocabulary_size
struct Manifest {
    std::vector<int> boundaries;   // first word ID of every barrel
    long long indexed_docs = 0;    // docs 0 .. indexed_docs-1 are inside the barrels
    long long vocabulary_size = 0;
};

inline void save_manifest(const std::string& index_dir, const Manifest& manifest) {
    Json json = Json::object();
    Json boundaries = Json::array();
    for (int b : manifest.boundaries) boundaries.push(Json(b));
    json.set("num_barrels", (long long)manifest.boundaries.size());
    json.set("boundaries", boundaries);
    json.set("indexed_docs", manifest.indexed_docs);
    json.set("vocabulary_size", manifest.vocabulary_size);
    std::string path = manifest_path(index_dir);
    write_whole_file(path + ".tmp", json.dump() + "\n");
    fs::rename(path + ".tmp", path);
}

inline Manifest load_manifest(const std::string& index_dir) {
    Json json = Json::parse(read_whole_file(manifest_path(index_dir)));
    Manifest manifest;
    for (const Json& b : json.get("boundaries").items) manifest.boundaries.push_back((int)b.as_int());
    manifest.indexed_docs = json.get("indexed_docs").as_int();
    manifest.vocabulary_size = json.get("vocabulary_size").as_int();
    return manifest;
}

// ---------------------------------------------------------------------------
// Step 1
// ---------------------------------------------------------------------------
// Split word IDs 0..V-1 into `num_barrels` consecutive ranges holding about
// the same number of postings (sum of df).  Returns the first word ID of
// every barrel, e.g. [0, 123, 541, ...].
//
// Equal-sized word ranges would be a bad idea: low word IDs belong to very
// common words (they were seen first), so barrel 0 would be huge.
inline std::vector<int> choose_boundaries(const std::vector<long long>& df, int num_barrels) {
    long long total = 0;
    for (long long d : df) total += d;
    if (total == 0) total = 1;
    double target = (double)total / num_barrels;     // postings per barrel we aim for
    std::vector<int> boundaries = {0};
    long long running = 0;                            // postings of all words before this one
    for (size_t word_id = 0; word_id < df.size(); word_id++) {
        if (running >= target * boundaries.size() && (int)boundaries.size() < num_barrels)
            boundaries.push_back((int)word_id);       // start a new barrel here
        running += df[word_id];
    }
    return boundaries;
}

// Which barrel holds word_id?  Binary search in the sorted boundaries list:
// the last boundary that is <= word_id.
inline int barrel_of(int word_id, const std::vector<int>& boundaries) {
    return (int)(std::upper_bound(boundaries.begin(), boundaries.end(), word_id) - boundaries.begin()) - 1;
}

// ---------------------------------------------------------------------------
// Step 2
// ---------------------------------------------------------------------------
// Copy every (word, document) entry of the forward index into the bucket of
// its barrel.  Bucket entry: word_id, doc_id, 4 counts, n_positions, positions...
inline void partition(const std::string& forward_path, const std::vector<int>& boundaries,
                      const std::vector<std::string>& bucket_paths) {
    std::vector<std::vector<uint32_t>> buckets(boundaries.size());
    std::vector<std::ofstream> files;
    for (const std::string& path : bucket_paths) files.emplace_back(path, std::ios::binary);

    auto flush = [&](size_t b) {
        files[b].write((const char*)buckets[b].data(), buckets[b].size() * 4);
        buckets[b].clear();
    };

    std::ifstream forward(forward_path, std::ios::binary);
    std::vector<uint32_t> record;
    while (read_forward_record(forward, record)) {
        uint32_t doc_id = record[0];
        size_t i = HEADER_SIZE;
        for (uint32_t w = 0; w < record[2]; w++) {
            uint32_t word_id = record[i];
            uint32_t n_positions = record[i + 5];
            size_t end = i + 6 + n_positions;
            std::vector<uint32_t>& bucket = buckets[barrel_of((int)word_id, boundaries)];
            bucket.push_back(word_id);
            bucket.push_back(doc_id);
            bucket.insert(bucket.end(), record.begin() + i + 1, record.begin() + end);  // counts, n_positions, positions
            i = end;
        }
        for (size_t b = 0; b < buckets.size(); b++)
            if (buckets[b].size() > FLUSH_SIZE) flush(b);
    }
    for (size_t b = 0; b < buckets.size(); b++) flush(b);
}

// ---------------------------------------------------------------------------
// Step 3
// ---------------------------------------------------------------------------
// Group a bucket's entries by word: word ID -> PostingList.
inline std::map<int, PostingList> postings_from_bucket(const std::string& bucket_path) {
    std::vector<uint32_t> data = load_array<uint32_t>(bucket_path);
    std::map<int, PostingList> lists;
    size_t i = 0;
    while (i < data.size()) {
        uint32_t word_id = data[i], doc_id = data[i + 1];
        uint32_t n_positions = data[i + 6];
        std::vector<uint32_t> positions(data.begin() + i + 7, data.begin() + i + 7 + n_positions);
        lists[(int)word_id].add(doc_id, &data[i + 2], positions);
        i += 7 + n_positions;
    }
    return lists;
}

// Swap finished temporary files into place.
inline void commit_files(const FileSwaps& swaps) {
    for (const auto& swap : swaps) fs::rename(swap.first, swap.second);
}

// Write one barrel file and its directory under TEMPORARY names.
// lists: word ID -> PostingList for words in [first_word, range_end).
//
// Returns the (temporary, final) file names; commit_files() swaps them in.
// Writing first and swapping later means a reader never sees a
// half-written barrel.
inline FileSwaps write_barrel(const std::string& index_dir, int barrel_no, int first_word, int range_end,
                              const std::map<int, PostingList>& lists) {
    std::vector<int64_t> directory(2 * (size_t)std::max(0, range_end - first_word), 0);
    std::string bin_path = barrel_path(index_dir, barrel_no, "bin");
    std::string dir_path = barrel_path(index_dir, barrel_no, "dir");
    std::ofstream file(bin_path + ".tmp", std::ios::binary);
    int64_t offset = 0;
    for (const auto& entry : lists) {              // std::map: sorted by word ID
        std::string data = entry.second.to_bytes();
        file.write(data.data(), data.size());
        size_t slot = 2 * (size_t)(entry.first - first_word);
        directory[slot] = offset;                   // where the list starts
        directory[slot + 1] = (int64_t)data.size(); // how many bytes it has
        offset += (int64_t)data.size();
    }
    file.close();
    save_array(dir_path + ".tmp", directory);
    return {{bin_path + ".tmp", bin_path}, {dir_path + ".tmp", dir_path}};
}

inline Manifest build_inverted_index(const std::string& index_dir, const std::string& forward_path,
                                     const Lexicon& lexicon, long long num_docs, int num_barrels = NUM_BARRELS) {
    auto start = std::chrono::steady_clock::now();
    auto seconds = [&]() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
    fs::create_directories(join_path(index_dir, BARRELS_DIR));
    std::vector<int> boundaries = choose_boundaries(lexicon.df, num_barrels);
    int vocabulary = (int)lexicon.size();
    std::cout << "Building inverted index: " << vocabulary << " words into " << boundaries.size() << " barrels\n";

    std::vector<std::string> bucket_paths;
    for (size_t b = 0; b < boundaries.size(); b++) bucket_paths.push_back(barrel_path(index_dir, (int)b, "bucket"));
    partition(forward_path, boundaries, bucket_paths);
    std::cout << "  partitioned forward index in " << seconds() << " s\n";

    for (size_t b = 0; b < boundaries.size(); b++) {
        int range_end = (b + 1 < boundaries.size()) ? boundaries[b + 1] : vocabulary;
        std::map<int, PostingList> lists = postings_from_bucket(bucket_paths[b]);
        commit_files(write_barrel(index_dir, (int)b, boundaries[b], range_end, lists));
        fs::remove(bucket_paths[b]);
    }

    Manifest manifest;
    manifest.boundaries = boundaries;
    manifest.indexed_docs = num_docs;
    manifest.vocabulary_size = vocabulary;
    save_manifest(index_dir, manifest);
    std::cout << "  inverted index + barrels done in " << seconds() << " s\n";
    return manifest;
}
