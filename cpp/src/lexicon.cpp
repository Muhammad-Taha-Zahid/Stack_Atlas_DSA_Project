// lexicon.cpp - see lexicon.hpp. Owner: Uswa Fatima (575207)
#include "lexicon.hpp"

#include <fstream>
#include <sstream>
#include <stdexcept>

#include "doc_reader.hpp"
#include "tokenizer.hpp"

std::uint32_t Lexicon::addWord(const std::string& word) {
    auto it = ids_.find(word);
    if (it != ids_.end()) return it->second;
    std::uint32_t id = size();                 // next dense ID: first-seen order
    ids_.emplace(word, id);
    words_.push_back(word);
    info_.emplace_back();
    return id;
}

std::uint32_t Lexicon::find(const std::string& word) const {
    auto it = ids_.find(word);
    return it == ids_.end() ? kNotFound : it->second;
}

void Lexicon::save(const std::string& path) const {
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("cannot write " + path);
    out << "# word\twordID\tdocFreq\tbarrelID\toffset\tlength\tshortOffset\tshortLength\n";
    for (std::uint32_t id = 0; id < size(); ++id) {   // ascending wordID
        const WordInfo& w = info_[id];
        out << words_[id] << '\t' << id << '\t' << w.docFreq << '\t' << w.barrelID
            << '\t' << w.offset << '\t' << w.length
            << '\t' << w.shortOffset << '\t' << w.shortLength << '\n';
    }
}

void Lexicon::load(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    ids_.clear(); words_.clear(); info_.clear();
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;  // header / blank
        std::istringstream fields(line);               // words never contain spaces or tabs
        std::string word;
        std::uint32_t id = 0;
        WordInfo w;
        fields >> word >> id >> w.docFreq >> w.barrelID >> w.offset >> w.length;
        if (!fields) throw std::runtime_error("bad line in lexicon.txt: " + line);
        // the short-tier columns were added in Deliverable 3; an old file has none
        if (!(fields >> w.shortOffset >> w.shortLength)) w.shortOffset = w.shortLength = 0;
        if (id != size()) throw std::runtime_error("lexicon.txt is not in wordID order");
        addWord(word);
        info_[id] = w;
    }
}

Lexicon buildLexicon(const std::string& docsPath) {
    Lexicon lex;
    DocReader reader(docsPath);
    Document doc;
    // lastDoc[wordID] = last document in which we counted this word. Comparing with
    // the current docID counts each word once per document in O(1), without a
    // per-document set. Trades 4 bytes per word of memory for that speed.
    std::vector<std::uint32_t> lastDoc;
    while (reader.next(doc)) {
        for (const std::string& text : doc.fields) {
            for (const std::string& token : tokenize(text)) {
                std::uint32_t id = lex.addWord(token);
                if (id == lastDoc.size()) lastDoc.push_back(Lexicon::kNotFound);  // new word
                if (lastDoc[id] != doc.docID) {
                    lastDoc[id] = doc.docID;
                    ++lex.info(id).docFreq;
                }
            }
        }
    }
    return lex;
}
