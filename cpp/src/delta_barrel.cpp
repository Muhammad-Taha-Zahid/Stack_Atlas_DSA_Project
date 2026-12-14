#include "delta_barrel.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "barrel_codec.hpp"
#include "barrels.hpp"
#include "hits.hpp"
#include "tokenizer.hpp"

namespace {
std::uint16_t extractYear(const std::string& isoDate) {
    if (isoDate.size() < 4) return 2026;
    for (int i = 0; i < 4; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(isoDate[i]))) return 2026;
    }
    return static_cast<std::uint16_t>(std::stoi(isoDate.substr(0, 4)));
}

std::string buildSnippet(const std::string& q, const std::string& a) {
    const std::string& src = q.empty() ? a : q;
    std::string out;
    out.reserve(std::min<std::size_t>(src.size(), 164));
    bool lastSpace = true;
    for (unsigned char ch : src) {
        if (std::isspace(ch)) {
            if (!lastSpace && !out.empty()) {
                out.push_back(' ');
                lastSpace = true;
            }
        } else {
            out.push_back(static_cast<char>(ch));
            lastSpace = false;
        }
        if (out.size() >= 160) {
            out += "...";
            break;
        }
    }
    if (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// Minimal recursive-descent JSON parser supporting objects, arrays, strings, numbers, and booleans.
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolVal = false;
    double numVal = 0.0;
    std::string strVal;
    std::vector<JsonValue> arrVal;
    std::unordered_map<std::string, JsonValue> objVal;

    std::string asString(const std::string& key, const std::string& def = "") const {
        auto it = objVal.find(key);
        if (it == objVal.end()) return def;
        if (it->second.type == Type::String) return it->second.strVal;
        if (it->second.type == Type::Number) return std::to_string(static_cast<long long>(it->second.numVal));
        if (it->second.type == Type::Array) {
            std::string joined;
            for (const auto& el : it->second.arrVal) {
                if (el.type == Type::String) {
                    if (!joined.empty()) joined += ' ';
                    joined += el.strVal;
                }
            }
            return joined.empty() ? def : joined;
        }
        return def;
    }

    std::int32_t asInt(const std::string& key, std::int32_t def = 0) const {
        auto it = objVal.find(key);
        if (it == objVal.end()) return def;
        if (it->second.type == Type::Number) return static_cast<std::int32_t>(it->second.numVal);
        if (it->second.type == Type::String) {
            try {
                return static_cast<std::int32_t>(std::stol(it->second.strVal));
            } catch (...) {
                return def;
            }
        }
        return def;
    }

    bool asBool(const std::string& key, bool def = false) const {
        auto it = objVal.find(key);
        if (it == objVal.end()) return def;
        if (it->second.type == Type::Bool) return it->second.boolVal;
        if (it->second.type == Type::Number) return it->second.numVal != 0.0;
        if (it->second.type == Type::String) {
            return it->second.strVal == "true" || it->second.strVal == "1";
        }
        return def;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : src_(src) {}

    JsonValue parse() {
        skipWs();
        return parseValue();
    }

private:
    void skipWs() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    JsonValue parseValue() {
        skipWs();
        if (pos_ >= src_.size()) throw std::runtime_error("unexpected end of JSON");
        char c = src_[pos_];
        if (c == '{') return parseObject();
        if (c == '[') return parseArray();
        if (c == '"') {
            JsonValue v;
            v.type = JsonValue::Type::String;
            v.strVal = parseString();
            return v;
        }
        if (c == 't' && src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            JsonValue v;
            v.type = JsonValue::Type::Bool;
            v.boolVal = true;
            return v;
        }
        if (c == 'f' && src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            JsonValue v;
            v.type = JsonValue::Type::Bool;
            v.boolVal = false;
            return v;
        }
        if (c == 'n' && src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            return JsonValue{};
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parseNumber();
        }
        throw std::runtime_error("invalid JSON token");
    }

    std::string parseString() {
        if (src_[pos_] != '"') throw std::runtime_error("expected '\"'");
        ++pos_;
        std::string out;
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return out;
            if (c == '\\' && pos_ < src_.size()) {
                char esc = src_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 <= src_.size()) pos_ += 4;
                        out.push_back('?');
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("unterminated JSON string");
    }

    JsonValue parseNumber() {
        std::size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        JsonValue v;
        v.type = JsonValue::Type::Number;
        v.numVal = std::stod(src_.substr(start, pos_ - start));
        return v;
    }

    JsonValue parseArray() {
        ++pos_;  // '['
        JsonValue v;
        v.type = JsonValue::Type::Array;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return v;
        }
        while (pos_ < src_.size()) {
            v.arrVal.push_back(parseValue());
            skipWs();
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                return v;
            }
            if (pos_ >= src_.size() || src_[pos_] != ',') {
                throw std::runtime_error("expected ',' or ']' in JSON array");
            }
            ++pos_;
        }
        throw std::runtime_error("unterminated JSON array");
    }

    JsonValue parseObject() {
        ++pos_;  // '{'
        JsonValue v;
        v.type = JsonValue::Type::Object;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return v;
        }
        while (pos_ < src_.size()) {
            skipWs();
            std::string key = parseString();
            skipWs();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                throw std::runtime_error("expected ':' in JSON object");
            }
            ++pos_;
            v.objVal[std::move(key)] = parseValue();
            skipWs();
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                return v;
            }
            if (pos_ >= src_.size() || src_[pos_] != ',') {
                throw std::runtime_error("expected ',' or '}' in JSON object");
            }
            ++pos_;
        }
        throw std::runtime_error("unterminated JSON object");
    }

    const std::string& src_;
    std::size_t pos_ = 0;
};

RawDocumentInput rawDocFromJson(const JsonValue& obj) {
    if (obj.type != JsonValue::Type::Object) {
        throw std::runtime_error("JSON document entry must be an object");
    }
    RawDocumentInput doc;
    doc.site = obj.asString("site", "json");
    doc.score = obj.asInt("score", 0);
    doc.viewCount = obj.asInt("views", obj.asInt("viewCount", 0));
    doc.answerCount = obj.asInt("answers", obj.asInt("answerCount", 0));
    doc.hasAccepted = obj.asBool("accepted", obj.asBool("hasAccepted", false));
    doc.creationDate = obj.asString("date", obj.asString("creationDate", "2026-12-14T00:00:00.000"));
    doc.title = obj.asString("title", "");
    doc.tags = obj.asString("tags", "");
    doc.question = obj.asString("question", obj.asString("body", obj.asString("text", "")));
    doc.answer = obj.asString("answer", "");
    doc.code = obj.asString("code", "");
    return doc;
}

void mergeSortedPostingLists(PostingList& dst, const PostingList& src) {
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

PostingList readExistingBlock(const std::string& binPath, std::uint64_t offset, std::uint32_t length) {
    if (length == 0) return {};
    std::ifstream in(binPath, std::ios::binary);
    if (!in) return {};
    in.seekg(static_cast<std::streamoff>(offset));
    std::vector<std::uint8_t> buf(length);
    in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(length));
    if (!in) return {};

    stackatlas::Doclist decoded = stackatlas::decode_doclist(buf.data(), buf.size());
    PostingList out;
    out.reserve(decoded.size());
    for (const auto& entry : decoded) {
        Posting p;
        p.docID = entry.doc_id;
        p.hits.assign(entry.hits.begin(), entry.hits.end());
        out.push_back(std::move(p));
    }
    return out;
}

std::vector<std::uint8_t> encodePostingBlock(const PostingList& list) {
    stackatlas::Doclist dl;
    dl.reserve(list.size());
    for (const Posting& p : list) {
        stackatlas::Posting e;
        e.doc_id = p.docID;
        e.hits.assign(p.hits.begin(), p.hits.end());
        dl.push_back(std::move(e));
    }
    return stackatlas::encode_doclist(dl);
}
}  // namespace

DeltaBarrel::DeltaBarrel(std::string indexDir, std::uint32_t startingNextDocID)
    : indexDir_(std::move(indexDir)),
      nextDocID_(startingNextDocID),
      active_(std::make_shared<Snapshot>()) {}

DeltaBarrel::~DeltaBarrel() {
    waitForMerge();
}

void DeltaBarrel::appendToSnapshot(Snapshot& snap, std::uint32_t docID,
                                   const RawDocumentInput& input) {
    DocMeta meta;
    meta.docID = docID;
    meta.site = input.site;
    meta.score = input.score;
    meta.viewCount = input.viewCount;
    meta.answerCount = input.answerCount;
    meta.hasAccepted = input.hasAccepted;
    meta.creationDate = input.creationDate;
    meta.creationYear = extractYear(input.creationDate);
    meta.title = input.title;
    meta.tags = input.tags;
    meta.snippet = buildSnippet(input.question, input.answer);
    snap.docs[docID] = std::move(meta);

    const std::string fieldTexts[kNumFields] = {
        input.title,
        input.tags,
        input.question,
        input.answer,
        input.code,
    };

    std::unordered_map<std::string, std::vector<Hit>> fullHitsByWord;
    std::unordered_map<std::string, std::vector<Hit>> shortHitsByWord;

    for (int f = 0; f < kNumFields; ++f) {
        Field field = static_cast<Field>(f);
        std::vector<std::string> tokens = tokenize(fieldTexts[f]);
        for (std::size_t pos = 0; pos < tokens.size(); ++pos) {
            Hit h = packHit(field, static_cast<std::uint32_t>(pos));
            fullHitsByWord[tokens[pos]].push_back(h);
            if (isShortHit(h)) {
                shortHitsByWord[tokens[pos]].push_back(h);
            }
        }
    }

    for (auto& [word, hits] : fullHitsByWord) {
        std::sort(hits.begin(), hits.end());
        PostingList& plist = snap.fullPostings[word];
        if (!plist.empty() && plist.back().docID == docID) {
            plist.back().hits = std::move(hits);
        } else {
            plist.push_back(Posting{docID, std::move(hits)});
        }
    }

    for (auto& [word, hits] : shortHitsByWord) {
        std::sort(hits.begin(), hits.end());
        PostingList& plist = snap.shortPostings[word];
        if (!plist.empty() && plist.back().docID == docID) {
            plist.back().hits = std::move(hits);
        } else {
            plist.push_back(Posting{docID, std::move(hits)});
        }
    }
}

std::uint32_t DeltaBarrel::ingestDocument(const RawDocumentInput& doc) {
    std::uint32_t docID = nextDocID_.fetch_add(1);
    std::unique_lock lock(rwMutex_);
    appendToSnapshot(*active_, docID, doc);
    totalIngested_.fetch_add(1);
    return docID;
}

std::vector<std::uint32_t> DeltaBarrel::ingestJsonFile(const std::string& jsonPath) {
    std::ifstream in(jsonPath, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open JSON file: " + jsonPath);
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    JsonValue root = JsonParser(ss.str()).parse();

    std::vector<RawDocumentInput> docs;
    if (root.type == JsonValue::Type::Array) {
        docs.reserve(root.arrVal.size());
        for (const auto& item : root.arrVal) {
            docs.push_back(rawDocFromJson(item));
        }
    } else if (root.type == JsonValue::Type::Object) {
        docs.push_back(rawDocFromJson(root));
    } else {
        throw std::runtime_error("JSON root must be an object or array of objects");
    }

    std::vector<std::uint32_t> ids;
    ids.reserve(docs.size());
    std::unique_lock lock(rwMutex_);
    for (const auto& d : docs) {
        std::uint32_t docID = nextDocID_.fetch_add(1);
        appendToSnapshot(*active_, docID, d);
        ids.push_back(docID);
    }
    totalIngested_.fetch_add(ids.size());
    return ids;
}

std::uint32_t DeltaBarrel::ingestTextFile(const std::string& txtPath,
                                          const std::string& customTitle,
                                          const std::string& tags) {
    std::ifstream in(txtPath, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot open text file: " + txtPath);
    }

    std::string firstLine;
    std::ostringstream rest;
    std::string line;
    bool gotTitle = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!gotTitle) {
            if (!line.empty()) {
                firstLine = line;
                gotTitle = true;
            }
        } else {
            rest << line << "\n";
        }
    }

    RawDocumentInput doc;
    doc.site = "textfile";
    doc.tags = tags;
    if (!customTitle.empty()) {
        doc.title = customTitle;
        doc.question = firstLine.empty() ? rest.str() : (firstLine + "\n" + rest.str());
    } else {
        doc.title = firstLine.empty()
                        ? std::filesystem::path(txtPath).stem().string()
                        : firstLine;
        doc.question = rest.str();
    }

    return ingestDocument(doc);
}

std::vector<PostingList> DeltaBarrel::queryPostings(const std::vector<std::string>& tokens,
                                                    Tier tier) const {
    std::shared_lock lock(rwMutex_);
    std::vector<PostingList> out(tokens.size());

    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const std::string& w = tokens[i];
        if (frozen_) {
            const auto& map = (tier == Tier::Short) ? frozen_->shortPostings : frozen_->fullPostings;
            auto it = map.find(w);
            if (it != map.end()) {
                mergeSortedPostingLists(out[i], it->second);
            }
        }
        if (active_) {
            const auto& map = (tier == Tier::Short) ? active_->shortPostings : active_->fullPostings;
            auto it = map.find(w);
            if (it != map.end()) {
                mergeSortedPostingLists(out[i], it->second);
            }
        }
    }
    return out;
}

std::optional<DocMeta> DeltaBarrel::getMeta(std::uint32_t docID) const {
    std::shared_lock lock(rwMutex_);
    if (active_) {
        auto it = active_->docs.find(docID);
        if (it != active_->docs.end()) return it->second;
    }
    if (frozen_) {
        auto it = frozen_->docs.find(docID);
        if (it != frozen_->docs.end()) return it->second;
    }
    return std::nullopt;
}

std::uint32_t DeltaBarrel::deltaDocFreq(const std::string& word) const {
    std::shared_lock lock(rwMutex_);
    std::uint32_t count = 0;
    if (frozen_) {
        auto it = frozen_->fullPostings.find(word);
        if (it != frozen_->fullPostings.end()) count += static_cast<std::uint32_t>(it->second.size());
    }
    if (active_) {
        auto it = active_->fullPostings.find(word);
        if (it != active_->fullPostings.end()) count += static_cast<std::uint32_t>(it->second.size());
    }
    return count;
}

void DeltaBarrel::mergeSnapshotToDisk(std::shared_ptr<Snapshot> snap) {
    if (!snap || snap->docs.empty()) return;

    Lexicon lex;
    std::string lexPath = indexDir_ + "/lexicon.txt";
    if (std::filesystem::exists(lexPath)) {
        lex.load(lexPath);
    }

    BarrelMap barrelMap;
    std::string barrelsPath = indexDir_ + "/barrels.txt";
    bool hasBarrels = std::filesystem::exists(barrelsPath);
    if (hasBarrels) {
        barrelMap.load(barrelsPath);
    }

    // 1. Register any brand-new vocabulary words in Lexicon
    for (const auto& [word, _] : snap->fullPostings) {
        if (lex.find(word) == Lexicon::kNotFound) {
            std::uint32_t newID = lex.addWord(word);
            if (hasBarrels && barrelMap.numBarrels() > 0) {
                lex.info(newID).barrelID = barrelMap.numBarrels() - 1;
            } else {
                lex.info(newID).barrelID = 0;
            }
        }
    }

    // 2. Append merged posting blocks to target barrels (no locking on search readers!)
    for (const auto& [word, deltaFull] : snap->fullPostings) {
        std::uint32_t wordID = lex.find(word);
        WordInfo& info = lex.info(wordID);
        std::uint32_t bID = info.barrelID;

        std::string fullBin = barrelFile(indexDir_, Tier::Full, bID, "bin");
        PostingList mergedFull = readExistingBlock(fullBin, info.offset, info.length);
        mergeSortedPostingLists(mergedFull, deltaFull);

        std::vector<std::uint8_t> encodedFull = encodePostingBlock(mergedFull);
        std::ofstream fullOut(fullBin, std::ios::binary | std::ios::app);
        if (!fullOut) throw std::runtime_error("cannot append to " + fullBin);
        fullOut.seekp(0, std::ios::end);
        std::uint64_t newFullOffset = static_cast<std::uint64_t>(fullOut.tellp());
        fullOut.write(reinterpret_cast<const char*>(encodedFull.data()),
                      static_cast<std::streamsize>(encodedFull.size()));
        fullOut.close();

        info.docFreq = static_cast<std::uint32_t>(mergedFull.size());
        info.offset = newFullOffset;
        info.length = static_cast<std::uint32_t>(encodedFull.size());

        auto shortIt = snap->shortPostings.find(word);
        if (shortIt != snap->shortPostings.end() && !shortIt->second.empty()) {
            std::string shortBin = barrelFile(indexDir_, Tier::Short, bID, "bin");
            PostingList mergedShort = readExistingBlock(shortBin, info.shortOffset, info.shortLength);
            mergeSortedPostingLists(mergedShort, shortIt->second);

            std::vector<std::uint8_t> encodedShort = encodePostingBlock(mergedShort);
            std::ofstream shortOut(shortBin, std::ios::binary | std::ios::app);
            if (!shortOut) throw std::runtime_error("cannot append to " + shortBin);
            shortOut.seekp(0, std::ios::end);
            std::uint64_t newShortOffset = static_cast<std::uint64_t>(shortOut.tellp());
            shortOut.write(reinterpret_cast<const char*>(encodedShort.data()),
                           static_cast<std::streamsize>(encodedShort.size()));
            shortOut.close();

            info.shortOffset = newShortOffset;
            info.shortLength = static_cast<std::uint32_t>(encodedShort.size());
        }
    }

    // 3. Append delta DocMeta records to docs_meta.bin & update docs_meta.idx atomically
    std::string metaBinPath = indexDir_ + "/docs_meta.bin";
    std::string metaIdxPath = indexDir_ + "/docs_meta.idx";
    std::string metaIdxTmp = metaIdxPath + ".tmp";

    struct IdxRow {
        std::uint32_t docID;
        std::uint64_t offset;
        std::uint32_t length;
    };
    std::vector<IdxRow> rows;

    if (std::filesystem::exists(metaIdxPath)) {
        std::ifstream idxIn(metaIdxPath, std::ios::binary);
        IdxRow r{};
        while (idxIn.read(reinterpret_cast<char*>(&r.docID), sizeof(r.docID)) &&
               idxIn.read(reinterpret_cast<char*>(&r.offset), sizeof(r.offset)) &&
               idxIn.read(reinterpret_cast<char*>(&r.length), sizeof(r.length))) {
            rows.push_back(r);
        }
    }

    std::ofstream binOut(metaBinPath, std::ios::binary | std::ios::app);
    if (!binOut) throw std::runtime_error("cannot append to " + metaBinPath);
    binOut.seekp(0, std::ios::end);

    for (const auto& [docID, meta] : snap->docs) {
        std::uint64_t offset = static_cast<std::uint64_t>(binOut.tellp());
        std::uint32_t len = writeDocMetaRecord(binOut, meta);
        rows.push_back({docID, offset, len});
    }
    binOut.close();

    std::sort(rows.begin(), rows.end(),
              [](const IdxRow& a, const IdxRow& b) { return a.docID < b.docID; });

    std::ofstream idxOut(metaIdxTmp, std::ios::binary | std::ios::trunc);
    if (!idxOut) throw std::runtime_error("cannot write " + metaIdxTmp);
    for (const auto& r : rows) {
        idxOut.write(reinterpret_cast<const char*>(&r.docID), sizeof(r.docID));
        idxOut.write(reinterpret_cast<const char*>(&r.offset), sizeof(r.offset));
        idxOut.write(reinterpret_cast<const char*>(&r.length), sizeof(r.length));
    }
    idxOut.close();
    std::filesystem::rename(metaIdxTmp, metaIdxPath);

    // 4. Atomically publish updated lexicon.txt
    std::string lexTmp = lexPath + ".tmp";
    lex.save(lexTmp);
    std::filesystem::rename(lexTmp, lexPath);
}

bool DeltaBarrel::triggerAsyncMerge(std::function<void()> onMerged) {
    bool expected = false;
    if (!mergeInProgress_.compare_exchange_strong(expected, true)) {
        return false;  // merge already running
    }

    std::shared_ptr<Snapshot> toMerge;
    {
        std::unique_lock lock(rwMutex_);
        if (active_->docs.empty()) {
            mergeInProgress_.store(false);
            return false;
        }
        toMerge = active_;
        frozen_ = toMerge;
        active_ = std::make_shared<Snapshot>();
    }

    std::lock_guard fLock(mergeFutureMutex_);
    mergeFuture_ = std::async(std::launch::async, [this, toMerge, cb = std::move(onMerged)]() {
        try {
            mergeSnapshotToDisk(toMerge);
        } catch (...) {
            std::unique_lock lock(rwMutex_);
            frozen_.reset();
            mergeInProgress_.store(false);
            throw;
        }
        {
            std::unique_lock lock(rwMutex_);
            frozen_.reset();
        }
        mergesCompleted_.fetch_add(1);
        mergeInProgress_.store(false);
        if (cb) cb();
    });
    return true;
}

void DeltaBarrel::waitForMerge() {
    std::future<void> fut;
    {
        std::lock_guard fLock(mergeFutureMutex_);
        if (!mergeFuture_.valid()) return;
        fut = std::move(mergeFuture_);
    }
    fut.get();
}

DeltaStats DeltaBarrel::stats() const {
    std::shared_lock lock(rwMutex_);
    DeltaStats s;
    s.activeDocs = active_ ? active_->docs.size() : 0;
    s.frozenDocs = frozen_ ? frozen_->docs.size() : 0;
    s.totalIngested = totalIngested_.load();
    s.mergesCompleted = mergesCompleted_.load();
    s.mergeInProgress = mergeInProgress_.load();
    return s;
}
