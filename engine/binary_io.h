// binary_io.h - tiny helpers to save and load arrays of numbers.
//
// Owner: Member 1 - Muhammad Muthar
//
// A std::vector<int32_t> keeps its numbers packed tightly in memory, one
// after another (like a C array).  So we can write the whole vector to a
// file with ONE call, and read it back with ONE call - very fast.
//
// Number types we use (same size on Windows, Linux and macOS):
//     uint8_t  = 1 byte,  0 .. 255
//     uint16_t = 2 bytes, 0 .. 65,535
//     uint32_t = 4 bytes, 0 .. 4,294,967,295
//     int32_t  = 4 bytes, can be negative
//     int64_t  = 8 bytes, can be negative
#pragma once
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// "index" + "lexicon.txt" -> "index/lexicon.txt"
inline std::string join_path(const std::string& folder, const std::string& name) {
    return (fs::path(folder) / name).string();
}

inline bool file_exists(const std::string& path) {
    return fs::exists(path);
}

// Write a whole vector of numbers to a file (overwrites the file).
template <typename Number>
void save_array(const std::string& path, const std::vector<Number>& values) {
    std::ofstream file(path, std::ios::binary);
    file.write((const char*)values.data(), values.size() * sizeof(Number));
}

// Add ONE number to the end of an array file.
template <typename Number>
void append_to_array_file(const std::string& path, Number value) {
    std::ofstream file(path, std::ios::binary | std::ios::app);
    file.write((const char*)&value, sizeof(Number));
}

// Read a whole array file back.  A missing file gives an empty vector.
template <typename Number>
std::vector<Number> load_array(const std::string& path) {
    std::vector<Number> values;
    std::ifstream file(path, std::ios::binary);
    if (!file) return values;
    file.seekg(0, std::ios::end);
    size_t bytes = (size_t)file.tellg();
    file.seekg(0);
    values.resize(bytes / sizeof(Number));
    file.read((char*)values.data(), values.size() * sizeof(Number));
    return values;
}

// The whole content of a file as one string ("" if it cannot be opened).
inline std::string read_whole_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

inline void write_whole_file(const std::string& path, const std::string& content) {
    std::ofstream file(path, std::ios::binary);
    file << content;
}
