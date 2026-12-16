// inspect_index.h - prints the index in a human-readable form.  Handy in the
// viva to SHOW the lexicon, forward index, inverted index and barrels.
//
// Owner: Member 1 - Muhammad Muthar (lexicon, forward) and Member 2 - Muhammad Saad Murtaza (inverted, barrels)
//
// Usage:
//     stackatlas inspect word python        # lexicon + posting list + barrel
//     stackatlas inspect doc 42             # forward index of document 42
//     stackatlas inspect barrels            # size of every barrel
#pragma once
#include <cstdio>
#include <iostream>
#include <string>

#include "../engine/barrels.h"
#include "../engine/docstore.h"
#include "../engine/forward_index.h"
#include "../engine/lexicon.h"

inline std::string first_numbers(const std::vector<uint32_t>& numbers, size_t count) {
    std::string out = "[";
    for (size_t i = 0; i < numbers.size() && i < count; i++) out += (i ? ", " : "") + std::to_string(numbers[i]);
    return out + "]";
}

inline void show_word(const std::string& index_dir, const std::string& word) {
    Lexicon lexicon = Lexicon::load(join_path(index_dir, LEXICON_FILE));
    int word_id = lexicon.get_id(to_lower(word));
    if (word_id == -1) {
        std::cout << "'" << word << "' is not in the lexicon\n";
        return;
    }
    std::cout << "LEXICON   '" << word << "' -> word ID " << word_id << "   df=" << lexicon.df[word_id]
              << "   cf=" << lexicon.cf[word_id] << "\n";
    BarrelReader reader(index_dir);
    int barrel_no;
    int64_t offset, length;
    if (!reader.location(word_id, barrel_no, offset, length)) {
        std::cout << "Not in the barrels yet (added after the build - it is in the in-memory delta)\n";
        return;
    }
    std::cout << "BARREL    word IDs from " << reader.manifest.boundaries[barrel_no] << " are in barrel " << barrel_no
              << "; posting list at byte " << offset << ", " << length << " bytes long\n";
    PostingListPtr postings = reader.get(word_id);
    std::cout << "POSTINGS  " << postings->size() << " documents.  First 10:\n";
    DocStore store(index_dir);
    for (size_t i = 0; i < postings->size() && i < 10; i++) {
        std::string counts;
        for (int f = 0; f < NUM_FIELDS; f++)
            counts += (f ? ", " : "") + FIELD_NAMES[f] + ": " + std::to_string(postings->field_count(i, f));
        std::string title = utf8_prefix(store.get((int)postings->doc_ids[i]).get("title").as_string(), 60);
        printf("   doc %6u  {%s}  positions %s  %s\n", postings->doc_ids[i], counts.c_str(),
               first_numbers(postings->positions_of(i), 8).c_str(), title.c_str());
    }
}

inline void show_doc(const std::string& index_dir, uint32_t doc_id) {
    Lexicon lexicon = Lexicon::load(join_path(index_dir, LEXICON_FILE));
    DocStore store(index_dir);
    if (doc_id >= store.size()) {
        std::cout << "There is no document " << doc_id << "\n";
        return;
    }
    std::cout << "DOCUMENT " << doc_id << ": " << store.get((int)doc_id).get("title").as_string() << "\n";
    std::ifstream file(join_path(index_dir, FORWARD_INDEX_FILE), std::ios::binary);
    std::vector<uint32_t> record;
    while (read_forward_record(file, record)) {
        if (record[0] != doc_id) continue;
        std::vector<ForwardEntry> entries = decode_record(record);
        std::cout << "FORWARD INDEX: " << entries.size() << " distinct words.  First 25 (by word ID):\n";
        for (size_t i = 0; i < entries.size() && i < 25; i++) {
            const ForwardEntry& e = entries[i];
            printf("   %7u %-18s title/tags/body/answers=(%u, %u, %u, %u)  positions %s\n", e.word_id,
                   lexicon.words[e.word_id].c_str(), e.counts[0], e.counts[1], e.counts[2], e.counts[3],
                   first_numbers(e.positions, 6).c_str());
        }
        return;
    }
    std::cout << "Not in the forward index (added after the build - it is in the in-memory delta)\n";
}

inline void show_barrels(const std::string& index_dir) {
    BarrelReader reader(index_dir);
    std::cout << reader.num_barrels() << " barrels, " << reader.indexed_docs() << " documents indexed\n";
    for (int b = 0; b < reader.num_barrels(); b++) {
        double mb = fs::file_size(barrel_path(index_dir, b, "bin")) / 1e6;
        std::string end = (b + 1 < reader.num_barrels()) ? std::to_string(reader.manifest.boundaries[b + 1] - 1) : "end";
        printf("   barrel %3d: word IDs %7d .. %-7s  %6.2f MB\n", b, reader.manifest.boundaries[b], end.c_str(), mb);
    }
}
