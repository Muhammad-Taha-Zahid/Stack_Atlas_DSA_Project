// json.h - a tiny JSON reader and writer, written from scratch.
//
// Helper file (not one of the DSA parts).  Our documents are stored as one
// JSON object per line (documents.jsonl), and the web API talks JSON, so we
// need to read and write it.
//
// A Json value is ONE of these:
//     null   true/false   number   "text"   [array]   {object}
//
//     Json doc = Json::object();
//     doc.set("title", "Binary trees");      ->  {"title": "Binary trees"}
//     doc.set("score", 12);                  ->  {"title": "Binary trees", "score": 12}
//     std::string line = doc.dump();         ->  the text above, on one line
//     Json back = Json::parse(line);         ->  the same value again
#pragma once
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

struct Json {
    enum Type { NUL, BOOL, NUMBER, STRING, ARRAY, OBJECT };

    Type type = NUL;
    bool boolean = false;
    bool is_integer = true;      // 12 is an integer, 1.5 is not
    long long integer = 0;       // used when is_integer
    double real = 0;             // used when not is_integer
    std::string text;            // used by STRING
    std::vector<Json> items;     // used by ARRAY
    std::vector<std::pair<std::string, Json>> fields;   // used by OBJECT (keeps the order)

    // ---- making values ------------------------------------------------------
    Json() {}
    Json(bool b) { type = BOOL; boolean = b; }
    Json(int n) { type = NUMBER; integer = n; }
    Json(long long n) { type = NUMBER; integer = n; }
    Json(unsigned int n) { type = NUMBER; integer = n; }
    Json(double d) { type = NUMBER; is_integer = false; real = d; }
    Json(const char* s) { type = STRING; text = s; }
    Json(const std::string& s) { type = STRING; text = s; }
    static Json array() { Json j; j.type = ARRAY; return j; }
    static Json object() { Json j; j.type = OBJECT; return j; }

    bool is_null() const { return type == NUL; }
    bool is_string() const { return type == STRING; }
    bool is_number() const { return type == NUMBER; }
    bool is_array() const { return type == ARRAY; }
    bool is_object() const { return type == OBJECT; }

    // ---- objects --------------------------------------------------------------
    // Pointer to the value of `key`, or nullptr if the object has no such key.
    const Json* find(const std::string& key) const {
        for (const auto& field : fields)
            if (field.first == key) return &field.second;
        return nullptr;
    }
    bool has(const std::string& key) const { return find(key) != nullptr; }

    // Value of key, or `fallback` when it is missing.
    Json get(const std::string& key, const Json& fallback = Json()) const {
        const Json* value = find(key);
        return value ? *value : fallback;
    }

    // Add a key, or replace its value if it is already there.
    void set(const std::string& key, const Json& value) {
        for (auto& field : fields)
            if (field.first == key) { field.second = value; return; }
        fields.push_back({key, value});
    }

    // ---- arrays ---------------------------------------------------------------
    void push(const Json& value) { items.push_back(value); }
    size_t size() const { return type == ARRAY ? items.size() : fields.size(); }

    // ---- reading numbers and text (with a default for anything else) ----------
    long long as_int(long long fallback = 0) const {
        if (type == NUMBER) return is_integer ? integer : (long long)real;
        if (type == BOOL) return boolean ? 1 : 0;
        return fallback;
    }
    double as_double() const {
        if (type == NUMBER) return is_integer ? (double)integer : real;
        return 0;
    }
    std::string as_string() const { return type == STRING ? text : ""; }

    // Like Python's bool(): null, false, 0, "" , [] and {} are false.
    bool truthy() const {
        switch (type) {
            case NUL: return false;
            case BOOL: return boolean;
            case NUMBER: return as_double() != 0;
            case STRING: return !text.empty();
            default: return size() > 0;
        }
    }

    // ---- writing --------------------------------------------------------------
    std::string dump() const {
        std::string out;
        write(out);
        return out;
    }

    void write(std::string& out) const {
        switch (type) {
            case NUL: out += "null"; break;
            case BOOL: out += boolean ? "true" : "false"; break;
            case NUMBER: out += is_integer ? std::to_string(integer) : number_text(real); break;
            case STRING: write_string(out, text); break;
            case ARRAY:
                out += '[';
                for (size_t i = 0; i < items.size(); i++) {
                    if (i > 0) out += ", ";
                    items[i].write(out);
                }
                out += ']';
                break;
            case OBJECT:
                out += '{';
                for (size_t i = 0; i < fields.size(); i++) {
                    if (i > 0) out += ", ";
                    write_string(out, fields[i].first);
                    out += ": ";
                    fields[i].second.write(out);
                }
                out += '}';
                break;
        }
    }

    // The shortest text that gives back exactly the same number (1.5, not 1.50000000001).
    static std::string number_text(double d) {
        if (std::isnan(d) || std::isinf(d)) return "null";
        char buffer[40];
        for (int digits = 1; digits <= 17; digits++) {
            snprintf(buffer, sizeof buffer, "%.*g", digits, d);
            if (std::strtod(buffer, nullptr) == d) break;
        }
        std::string s = buffer;
        if (s.find_first_of(".eE") == std::string::npos) s += ".0";   // 2.0 stays a decimal number
        return s;
    }

    // "a "quote"" -> "a \"quote\"" ; special characters get a backslash.
    static void write_string(std::string& out, const std::string& s) {
        out += '"';
        for (unsigned char c : s) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (c == '\t') out += "\\t";
            else if (c < 0x20) {
                char buffer[8];
                snprintf(buffer, sizeof buffer, "\\u%04x", c);
                out += buffer;
            } else out += (char)c;   // UTF-8 letters are copied as they are
        }
        out += '"';
    }

    // ---- reading ----------------------------------------------------------------
    // Turn JSON text into a value.  Throws std::runtime_error if the text is not valid JSON.
    static Json parse(const std::string& text) {
        size_t pos = 0;
        Json value = parse_value(text, pos);
        skip_spaces(text, pos);
        if (pos != text.size()) fail("extra text after the JSON value", pos);
        return value;
    }

private:
    static void fail(const std::string& message, size_t pos) {
        throw std::runtime_error(message + " (at character " + std::to_string(pos) + ")");
    }

    static void skip_spaces(const std::string& s, size_t& pos) {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\n' || s[pos] == '\r' || s[pos] == '\t'))
            pos++;
    }

    static bool starts_with(const std::string& s, size_t pos, const char* word) {
        return s.compare(pos, std::char_traits<char>::length(word), word) == 0;
    }

    static Json parse_value(const std::string& s, size_t& pos) {
        skip_spaces(s, pos);
        if (pos >= s.size()) fail("unexpected end of JSON", pos);
        char c = s[pos];
        if (c == '{') return parse_object(s, pos);
        if (c == '[') return parse_array(s, pos);
        if (c == '"') return Json(parse_string(s, pos));
        if (starts_with(s, pos, "true")) { pos += 4; return Json(true); }
        if (starts_with(s, pos, "false")) { pos += 5; return Json(false); }
        if (starts_with(s, pos, "null")) { pos += 4; return Json(); }
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number(s, pos);
        fail(std::string("unexpected character '") + c + "'", pos);
        return Json();
    }

    static Json parse_object(const std::string& s, size_t& pos) {
        Json object = Json::object();
        pos++;                                     // skip {
        skip_spaces(s, pos);
        if (pos < s.size() && s[pos] == '}') { pos++; return object; }
        while (true) {
            skip_spaces(s, pos);
            if (pos >= s.size() || s[pos] != '"') fail("expected a key in quotes", pos);
            std::string key = parse_string(s, pos);
            skip_spaces(s, pos);
            if (pos >= s.size() || s[pos] != ':') fail("expected ':'", pos);
            pos++;
            object.set(key, parse_value(s, pos));
            skip_spaces(s, pos);
            if (pos < s.size() && s[pos] == ',') { pos++; continue; }
            if (pos < s.size() && s[pos] == '}') { pos++; return object; }
            fail("expected ',' or '}'", pos);
        }
    }

    static Json parse_array(const std::string& s, size_t& pos) {
        Json array = Json::array();
        pos++;                                     // skip [
        skip_spaces(s, pos);
        if (pos < s.size() && s[pos] == ']') { pos++; return array; }
        while (true) {
            array.push(parse_value(s, pos));
            skip_spaces(s, pos);
            if (pos < s.size() && s[pos] == ',') { pos++; continue; }
            if (pos < s.size() && s[pos] == ']') { pos++; return array; }
            fail("expected ',' or ']'", pos);
        }
    }

    static Json parse_number(const std::string& s, size_t& pos) {
        size_t start = pos;
        if (s[pos] == '-') pos++;
        bool decimal = false;
        while (pos < s.size()) {
            char c = s[pos];
            if (c >= '0' && c <= '9') pos++;
            else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') { decimal = true; pos++; }
            else break;
        }
        std::string number = s.substr(start, pos - start);
        if (!decimal) return Json(std::stoll(number));
        return Json(std::stod(number));
    }

    static std::string parse_string(const std::string& s, size_t& pos) {
        std::string out;
        pos++;                                     // skip the opening "
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return out;
            if (c != '\\') { out += c; continue; }
            if (pos >= s.size()) break;
            char e = s[pos++];
            if (e == 'n') out += '\n';
            else if (e == 't') out += '\t';
            else if (e == 'r') out += '\r';
            else if (e == 'b') out += '\b';
            else if (e == 'f') out += '\f';
            else if (e == 'u') {                   // é -> é  (written back as UTF-8)
                unsigned code = read_hex4(s, pos);
                if (code >= 0xD800 && code <= 0xDBFF && starts_with(s, pos, "\\u")) {
                    pos += 2;                      // a "surrogate pair" = one emoji etc.
                    unsigned low = read_hex4(s, pos);
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                }
                append_utf8(out, code);
            } else out += e;                       // \" \\ \/
        }
        fail("a string is not closed", pos);
        return out;
    }

    static unsigned read_hex4(const std::string& s, size_t& pos) {
        if (pos + 4 > s.size()) fail("bad \\u escape", pos);
        unsigned code = std::stoul(s.substr(pos, 4), nullptr, 16);
        pos += 4;
        return code;
    }

public:
    // Write one Unicode character as UTF-8 bytes (1 to 4 bytes).
    static void append_utf8(std::string& out, unsigned code) {
        if (code < 0x80) out += (char)code;
        else if (code < 0x800) {
            out += (char)(0xC0 | (code >> 6));
            out += (char)(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += (char)(0xE0 | (code >> 12));
            out += (char)(0x80 | ((code >> 6) & 0x3F));
            out += (char)(0x80 | (code & 0x3F));
        } else {
            out += (char)(0xF0 | (code >> 18));
            out += (char)(0x80 | ((code >> 12) & 0x3F));
            out += (char)(0x80 | ((code >> 6) & 0x3F));
            out += (char)(0x80 | (code & 0x3F));
        }
    }
};
