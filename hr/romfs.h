// The game's romfs as files: a path under the romfs root read whole, and the `.zs` files decompressed with the game's
// zstd dictionaries (romfs/Pack/ZsDic.pack.zs, a SARC of *.zsdic, found by the dictionary id a frame names), as
// tools/dump/zs.py reads them.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct ZSTD_DDict_s;

namespace hr {

class Romfs {
public:
    /// root: the romfs folder (the dump's romfs/). error says why when ok() is false
    explicit Romfs(std::string root);
    ~Romfs();
    Romfs(const Romfs&) = delete;
    Romfs& operator=(const Romfs&) = delete;

    bool ok() const { return ok_; }
    const std::string& error() const { return error_; }
    const std::string& root() const { return root_; }

    /// The file at root/rel, decompressed when it is a zstd frame; false: missing or unreadable (error says why)
    bool read(const std::string& rel, std::vector<uint8_t>& out, std::string* error = nullptr) const;
    /// A zstd frame inside another file (a terrain tile's TARB) decompressed with the dictionary it names; false: not a
    /// frame, an unknown dictionary or corrupt
    bool decompress(const uint8_t* src, size_t n, std::vector<uint8_t>& out) const;

private:
    std::string root_, error_;
    bool ok_ = false;
    std::unordered_map<uint32_t, ZSTD_DDict_s*> dicts_;   // (by dictionary id)
};

/// A whole file's bytes; false: not readable
bool read_file(const std::string& path, std::vector<uint8_t>& out);
/// A zstd frame decompressed (dict: null, or a dictionary); false: not a frame or corrupt
bool zstd_decompress(const uint8_t* src, size_t n, const ZSTD_DDict_s* dict, std::vector<uint8_t>& out);
/// The SARC's members: (name, offset, size) of each in data
struct SarcEntry {
    std::string name;
    size_t offset = 0, size = 0;
};
bool sarc_entries(const std::vector<uint8_t>& data, std::vector<SarcEntry>& out);

}  // namespace hr
