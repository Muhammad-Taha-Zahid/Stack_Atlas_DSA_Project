// config.h - every setting of the search engine in one place.
//
// Keeping all numbers here means that during the viva we can say
// "to change how much votes matter, change W_VOTES in config.h"
// instead of searching through the code.
#pragma once
#include <string>

// ---------------------------------------------------------------------------
// File names inside the index folder (index/)
// ---------------------------------------------------------------------------
const std::string DOCUMENTS_FILE     = "documents.jsonl";   // one JSON document per line
const std::string DOC_OFFSETS_FILE   = "doc_offsets.bin";   // byte position of every line above
const std::string META_DIR           = "meta";              // ranking metadata arrays
const std::string LEXICON_FILE       = "lexicon.txt";       // word <tab> df <tab> cf ; line number = word ID
const std::string FORWARD_INDEX_FILE = "forward_index.bin"; // doc -> words (+ hits)
const std::string BARRELS_DIR        = "barrels";           // inverted index, split into barrels
const std::string QUERY_LOG_FILE     = "query_log.txt";     // every search, used by autocomplete
const std::string BIGRAMS_FILE       = "bigrams.tsv";       // word pairs in titles, used by autocomplete
const std::string GLOVE_VOCAB_FILE   = "glove_vocab.txt";   // words that have a GloVe vector
const std::string GLOVE_VECTORS_FILE = "glove_vectors.npy"; // their vectors (one row per word)

// ---------------------------------------------------------------------------
// Tokenizer
// ---------------------------------------------------------------------------
const int MAX_WORD_LENGTH = 40;   // longer "words" are usually hashes or junk

// ---------------------------------------------------------------------------
// Forward / inverted index
// ---------------------------------------------------------------------------
// Hit types: WHERE in the document a word occurred.
const int FIELD_TITLE   = 0;
const int FIELD_TAGS    = 1;
const int FIELD_BODY    = 2;   // the question text
const int FIELD_ANSWERS = 3;   // text of all answers
const int NUM_FIELDS    = 4;
const std::string FIELD_NAMES[NUM_FIELDS] = {"title", "tags", "body", "answers"};

// For one word in one document we keep at most this many positions.
// The COUNT is always exact; only the list of positions is cut short.
const int MAX_POSITIONS_PER_WORD = 32;

// Number of barrel files the inverted index is split into.
const int NUM_BARRELS = 64;

// How many posting lists / barrel directories we keep in memory (LRU caches).
const int POSTINGS_CACHE_SIZE = 512;
const int BARREL_DIRECTORY_CACHE_SIZE = 64;

// ---------------------------------------------------------------------------
// Ranking weights (see engine/ranking.h for the formula)
// ---------------------------------------------------------------------------
// How much one hit in each field is worth:      title  tags  body  answers
const double FIELD_WEIGHTS[NUM_FIELDS] =        {4.0,   3.0,  1.0,  0.5};

const double BM25_K1 = 1.2;    // how quickly extra occurrences stop helping
const double BM25_B  = 0.75;   // how much long documents are penalised

const double W_PROXIMITY = 3.0;   // bonus when all query words appear close together

const double W_VOTES    = 0.8;    // x log(1 + votes)
const double W_VIEWS    = 0.5;    // x log10(1 + views)
const double W_ACCEPTED = 1.0;    // question has an accepted answer
const double W_ANSWERED = 0.3;    // question has at least one answer
const double W_RECENCY  = 0.6;    // x (0 for the oldest post ... 1 for the newest)

// Only the best RERANK_DEPTH documents get the (slower) proximity check.
const int RERANK_DEPTH = 200;

// An all-words (AND) search is always followed by documents that contain only SOME of the
// words (relaxed / OR search), ranked after the full matches.  The "all words only"
// switch on the website turns this off.

// Words in more than this share of all documents are skipped in the relaxed search.
const double RELAXED_MAX_DF_RATIO = 1.0;   // 1.0 = every word counts, so ALL matching documents are shown

// ---------------------------------------------------------------------------
// Semantic search
// ---------------------------------------------------------------------------
const int    SEMANTIC_NEIGHBOURS     = 4;      // similar words added per query word
const double SEMANTIC_MIN_SIMILARITY = 0.60;   // cosine similarity needed to be "similar"
const double SEMANTIC_WEIGHT         = 0.6;    // expanded words count for 0.6 x similarity
inline int   SEMANTIC_MIN_DF         = 3;      // ignore expansion words that are very rare here
                                               // ("inline int" so the tests may lower it)

// ---------------------------------------------------------------------------
// Autocomplete and spelling
// ---------------------------------------------------------------------------
const int AUTOCOMPLETE_SUGGESTIONS = 5;
const int AUTOCOMPLETE_MIN_DF      = 2;   // words in fewer documents are not suggested
const int SPELLCHECK_MAX_DISTANCE  = 2;

// ---------------------------------------------------------------------------
// Dynamic documents and web
// ---------------------------------------------------------------------------
// When this many new documents are waiting in memory, merge them into the barrels.
const int DELTA_MERGE_THRESHOLD = 200;
const int RESULTS_PER_PAGE      = 10;
const int MAX_RESULTS_PER_PAGE  = 100;
const std::string SITE_URL = "https://softwareengineering.stackexchange.com";   // used when a document has no site

// ---------------------------------------------------------------------------
// The ten Stack Exchange sites StackAtlas indexes
// ---------------------------------------------------------------------------
// key = the folder name under data/dump/<key>/Posts.xml  (also stored with every document)
struct SiteInfo { const char* key; const char* name; const char* host; };
const int NUM_SITES = 10;
const SiteInfo SITES[NUM_SITES] = {
    {"cs",                 "Computer Science",     "cs.stackexchange.com"},
    {"softwareengineering","Software Engineering", "softwareengineering.stackexchange.com"},
    {"biology",            "Biology",              "biology.stackexchange.com"},
    {"chemistry",          "Chemistry",            "chemistry.stackexchange.com"},
    {"history",            "History",              "history.stackexchange.com"},
    {"philosophy",         "Philosophy",           "philosophy.stackexchange.com"},
    {"law",                "Law",                  "law.stackexchange.com"},
    {"academia",           "Academia",             "academia.stackexchange.com"},
    {"travel",             "Travel",               "travel.stackexchange.com"},
    {"cooking",            "Seasoned Advice",      "cooking.stackexchange.com"},
};
const int SITE_USER = 255;            // site number of documents added through the website

// Number of the site with this key, or SITE_USER if it is none of them.
inline int site_index(const std::string& key) {
    for (int i = 0; i < NUM_SITES; i++)
        if (key == SITES[i].key) return i;
    return SITE_USER;
}

// One thread per question; at most this many threads are kept per site (0 = all of them).
// The best-scored questions that have an answer are chosen (see engine/parser.h).
const int PER_SITE_LIMIT = 10000;
// Answers kept in a document: the accepted answer and the best-scored others, up to this number.
const int ANSWERS_KEPT = 3;
