// A consuming reader over a file in memory: a cursor that reads little-endian fields in their layout order, so a
// parser reads a structure top to bottom as its table in work/assets/formats.md lists it. Reads past the end throw
// ParseError. The NintendoWare conventions (BFRES, BFSHA, BNTX, SARC) are here too: a string is a u64 pointer to a u16
// length and the bytes; a dictionary (_DIC) is u32 magic, u32 count, then count + 1 nodes {u32 ref, u16 left, u16
// right, u64 key}, node 0 the root.
#pragma once

#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace hr {

struct ParseError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Strings a BFRES names by a 64-bit id instead of an offset (romfs/Shader/ExternalBinaryString.bfres.zs)
using ExternalStrings = std::unordered_map<uint64_t, std::string>;

class Reader {
public:
    Reader() = default;
    Reader(const uint8_t* base, size_t size, uint64_t pos = 0, const ExternalStrings* ext = nullptr)
        : base_(base), size_(size), pos_(pos), ext_(ext) {}

    /// Another cursor in the same file
    Reader at(uint64_t pos) const { return Reader(base_, size_, pos, ext_); }
    /// The cursor `n` records of `stride` bytes after pos (an array's element)
    Reader at(uint64_t pos, size_t stride, size_t n) const { return at(pos + stride * n); }
    uint64_t pos() const { return pos_; }
    size_t size() const { return size_; }
    const uint8_t* base() const { return base_; }

    template <class T> T read() {
        need(pos_, sizeof(T));
        T v;
        std::memcpy(&v, base_ + pos_, sizeof v);
        pos_ += sizeof v;
        return v;
    }
    uint8_t u8() { return read<uint8_t>(); }
    int8_t i8() { return read<int8_t>(); }
    uint16_t u16() { return read<uint16_t>(); }
    int16_t i16() { return read<int16_t>(); }
    uint32_t u32() { return read<uint32_t>(); }
    int32_t i32() { return read<int32_t>(); }
    uint64_t u64() { return read<uint64_t>(); }
    float f32() { return read<float>(); }
    /// A pointer field: a u64 file offset (0: none)
    uint64_t ptr() { return u64(); }
    Reader& skip(size_t n) {
        need(pos_, n);
        pos_ += n;
        return *this;
    }
    /// Checks and consumes a magic
    Reader& magic(const char* m) {
        const size_t n = std::strlen(m);
        need(pos_, n);
        if (std::memcmp(base_ + pos_, m, n)) throw ParseError(std::string("expected '") + m + "' at " + std::to_string(pos_));
        pos_ += n;
        return *this;
    }
    bool has_magic(const char* m) const {
        const size_t n = std::strlen(m);
        return pos_ + n <= size_ && !std::memcmp(base_ + pos_, m, n);
    }
    /// A string field (a pointer to a u16 length and the bytes; past the file: an external string's id)
    std::string str() { return string_at(ptr()); }
    std::string string_at(uint64_t p) const {
        if (!p) return {};
        if (p >= size_) {
            if (ext_)
                if (auto it = ext_->find(p); it != ext_->end()) return it->second;
            char t[32];
            std::snprintf(t, sizeof t, "<ext:%016llx>", (unsigned long long)p);
            return t;
        }
        Reader r = at(p);
        const uint16_t n = r.u16();
        return std::string((const char*)r.bytes(n), n);
    }
    /// A dictionary's keys in value order (at its pointer; 0: none)
    std::vector<std::string> dict_keys(uint64_t p) const {
        std::vector<std::string> out;
        if (!p) return out;
        Reader r = at(p);
        r.u32();
        const uint32_t n = r.u32();
        r.skip(16);   // (the root node)
        for (uint32_t i = 0; i < n; i++) {
            r.skip(8);
            out.push_back(r.str());
        }
        return out;
    }
    /// n string fields at p
    std::vector<std::string> strings(uint64_t p, size_t n) const {
        std::vector<std::string> out;
        if (!p) return out;
        Reader r = at(p);
        for (size_t i = 0; i < n; i++) out.push_back(r.str());
        return out;
    }
    /// n values of T at p
    template <class T> std::vector<T> array(uint64_t p, size_t n) const {
        std::vector<T> out;
        Reader r = at(p);
        for (size_t i = 0; i < n; i++) out.push_back(r.read<T>());
        return out;
    }
    /// n bytes at the cursor, consumed (a view into the file)
    const uint8_t* bytes(size_t n) {
        need(pos_, n);
        const uint8_t* p = base_ + pos_;
        pos_ += n;
        return p;
    }
    /// n bytes at p, checked (a view into the file)
    const uint8_t* view(uint64_t p, size_t n) const {
        need(p, n);
        return base_ + p;
    }

private:
    const uint8_t* base_ = nullptr;
    size_t size_ = 0;
    uint64_t pos_ = 0;
    const ExternalStrings* ext_ = nullptr;
    void need(uint64_t p, size_t n) const {
        if (p > size_ || n > size_ - p) throw ParseError("read past the end at " + std::to_string(p) + " (+" + std::to_string(n) + ")");
    }
};

}  // namespace hr
