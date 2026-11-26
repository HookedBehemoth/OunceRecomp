// The romfs reader (romfs.h).
#include "romfs.h"

#include "reader.h"

#include <cstdio>
#include <cstring>

#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>

namespace hr {


bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? (size_t)n : 0);
    const bool ok = n >= 0 && std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

bool zstd_decompress(const uint8_t* src, size_t n, const ZSTD_DDict_s* dict, std::vector<uint8_t>& out) {
    const unsigned long long size = ZSTD_getFrameContentSize(src, n);
    if (size == ZSTD_CONTENTSIZE_ERROR || size == ZSTD_CONTENTSIZE_UNKNOWN || size > (4ull << 30)) return false;
    out.resize((size_t)size);
    ZSTD_DCtx* dc = ZSTD_createDCtx();
    const size_t r = dict ? ZSTD_decompress_usingDDict(dc, out.data(), out.size(), src, n, dict)
                          : ZSTD_decompressDCtx(dc, out.data(), out.size(), src, n);
    ZSTD_freeDCtx(dc);
    return !ZSTD_isError(r) && r == size;
}

bool sarc_entries(const std::vector<uint8_t>& d, std::vector<SarcEntry>& out) {
    try {
        // (SARC 0x14: magic, u16 header size, u16 BOM, u32 file size, u32 data offset, u16 version, pad)
        const Reader file(d.data(), d.size());
        Reader h = file.at(0);
        h.magic("SARC");
        const uint16_t hs = h.u16();
        h.u16(), h.u32();
        const uint32_t data_off = h.u32();
        // (SFAT: magic, u16 header size, u16 node count, u32 hash key; nodes 0x10: u32 name hash, u32 attributes (bit 24: it
        // has a name, at 4 x the low 16 bits in the names), u32 data start, u32 data end (from the data offset))
        Reader fat = file.at(hs);
        fat.magic("SFAT");
        fat.u16();
        const uint16_t nodes = fat.u16();
        fat.u32();
        // (SFNT: magic, u16 header size, pad; then the names)
        Reader fnt = file.at(fat.pos() + 0x10ull * nodes);
        const uint64_t fnt_at = fnt.pos();
        fnt.magic("SFNT");
        const uint64_t names = fnt_at + fnt.u16();
        for (uint16_t i = 0; i < nodes; i++) {
            fat.u32();
            const uint32_t attr = fat.u32(), a = fat.u32(), b = fat.u32();
            SarcEntry s;
            if (attr >> 24 & 1) {
                const uint64_t p = names + 4ull * (attr & 0xffff);
                const char* nm = (const char*)file.view(p, 1);
                s.name.assign(nm, strnlen(nm, d.size() - p));
            }
            s.offset = (size_t)data_off + a, s.size = b >= a ? b - a : 0;
            file.view(s.offset, s.size);
            out.push_back(std::move(s));
        }
        return true;
    } catch (const ParseError&) {
        return false;
    }
}

Romfs::Romfs(std::string root) : root_(std::move(root)) {
    std::vector<uint8_t> z, pack;
    if (!read_file(root_ + "/Pack/ZsDic.pack.zs", z)) {
        error_ = "no " + root_ + "/Pack/ZsDic.pack.zs";
        return;
    }
    if (!zstd_decompress(z.data(), z.size(), nullptr, pack)) {
        error_ = "Pack/ZsDic.pack.zs is not a zstd frame";
        return;
    }
    std::vector<SarcEntry> es;
    if (!sarc_entries(pack, es)) {
        error_ = "Pack/ZsDic.pack.zs is not a SARC";
        return;
    }
    for (const SarcEntry& e : es) {
        // (a zstd dictionary: magic 0xEC30A437, then its u32 id)
        if (e.size < 8) continue;
        Reader r(pack.data(), pack.size(), e.offset);
        if (r.u32() != 0xEC30A437u) continue;
        const uint32_t id = r.u32();
        if (ZSTD_DDict* dd = ZSTD_createDDict(pack.data() + e.offset, e.size)) dicts_[id] = dd;
    }
    if (dicts_.empty()) {
        error_ = "Pack/ZsDic.pack.zs holds no dictionary";
        return;
    }
    ok_ = true;
}

Romfs::~Romfs() {
    for (auto& d : dicts_) ZSTD_freeDDict(d.second);
}

bool Romfs::read(const std::string& rel, std::vector<uint8_t>& out, std::string* error) const {
    std::vector<uint8_t> raw;
    if (!read_file(root_ + "/" + rel, raw)) {
        if (error) *error = "no file " + rel;
        return false;
    }
    if (raw.size() < 4 || Reader(raw.data(), raw.size()).u32() != 0xFD2FB528u) {
        out.swap(raw);
        return true;
    }
    const unsigned id = ZSTD_getDictID_fromFrame(raw.data(), raw.size());
    const ZSTD_DDict* dict = nullptr;
    if (id) {
        auto it = dicts_.find(id);
        if (it == dicts_.end()) {
            if (error) *error = rel + ": dictionary " + std::to_string(id) + " not in ZsDic.pack";
            return false;
        }
        dict = it->second;
    }
    if (!zstd_decompress(raw.data(), raw.size(), dict, out)) {
        if (error) *error = rel + ": not decompressed";
        return false;
    }
    return true;
}

bool Romfs::decompress(const uint8_t* src, size_t n, std::vector<uint8_t>& out) const {
    if (n < 4 || Reader(src, n).u32() != 0xFD2FB528u) return false;
    const unsigned id = ZSTD_getDictID_fromFrame(src, n);
    const ZSTD_DDict* dict = nullptr;
    if (id) {
        auto it = dicts_.find(id);
        if (it == dicts_.end()) return false;
        dict = it->second;
    }
    return zstd_decompress(src, n, dict, out);
}

}  // namespace hr
