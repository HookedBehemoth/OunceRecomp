// A BYML reader (v2-v7, both byte orders: "YB" little endian, "BY" big endian; tools/dump/byml_be.py): dictionaries,
// arrays, strings and numbers as a tree. The bancs are little endian; the bake files' bkdat.byaml big endian.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace hr {

struct BymlNode {
    uint8_t type = 0;   // (the BYML node type: 0xA0 string, 0xC0 array, 0xC1 dictionary, 0xD0..0xD6 numbers)
    double num = 0;     // (bool, int, uint, float, double; the 64-bit integers too, rounded)
    uint64_t u64 = 0;   // (0xD4 / 0xD5: the 64-bit integer's exact bits; the 32-bit integers' value)
    std::string str;
    std::vector<BymlNode> items;
    std::map<std::string, BymlNode> dict;
    /// A dictionary member; null: none
    const BymlNode* get(const std::string& key) const {
        const auto it = dict.find(key);
        return it == dict.end() ? nullptr : &it->second;
    }
};

/// The root node; false: not a BYML file (or a malformed one)
bool byml_read(const std::vector<uint8_t>& data, BymlNode& root);

}  // namespace hr
