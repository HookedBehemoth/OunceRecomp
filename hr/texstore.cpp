// The prepared texture store reader (texstore.h), after renderer/vk_assets.cpp's (gpu_assets_open, rec_at, read_range).
#include "texstore.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>

#include <zstd.h>

#include "reader.h"
#include "romfs.h"

namespace hr {

namespace {
uint32_t name_hash(const char* s, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}
/// A texture record (128 bytes, store.rs tex_record): u32 file, index in the BNTX, name offset and length, BNTX
/// format, VkFormat; u8 kind, status, view type, target; u8[4] channel map (VkComponentSwizzle each), u8[4] the BNTX's
/// channel sources; u8 dropped mips, u8 block height; u16 flags; u32 width, height, depth, layers, mips, first mip
/// record, first frame record, frames; u64 raw size; ...
struct Rec {
    uint32_t name_off = 0, name_len = 0, vk_format = 0;
    uint8_t status = 0, view = 0, map[4]{}, sel[4]{};
    uint32_t w = 0, h = 0, layers = 0, mips = 0, mip_first = 0, fr_first = 0, fr_n = 0;
    uint64_t raw = 0;
};
Rec rec_at(Reader r) {
    Rec x;
    r.u32(), r.u32();
    x.name_off = r.u32(), x.name_len = r.u32();
    r.u32();
    x.vk_format = r.u32();
    r.u8();
    x.status = r.u8(), x.view = r.u8();
    r.u8();
    for (uint8_t& c : x.map) c = r.u8();
    for (uint8_t& c : x.sel) c = r.u8();
    r.u8(), r.u8(), r.u16();
    x.w = r.u32(), x.h = r.u32();
    r.u32();
    x.layers = r.u32(), x.mips = r.u32(), x.mip_first = r.u32(), x.fr_first = r.u32(), x.fr_n = r.u32();
    x.raw = r.u64();
    return x;
}
}  // namespace

TexStore::~TexStore() {
    for (void* f : packs_)
        if (f) std::fclose((FILE*)f);
}

bool TexStore::open(const std::string& dir, std::string& error) {
    dir_ = dir;
    if (!read_file(dir + "/index.bin", idx_)) {
        error = "no prepared texture store (index.bin) at " + dir;
        return false;
    }
    try {
        // (header 128 bytes: magic, u32 version, u32 header size, u64 config hash, u32 counts of files, textures, mips,
        // frames, packs, string bytes; u64 offsets of the five tables; u16 sizes of the four records)
        Reader h(idx_.data(), idx_.size());
        h.magic("HKTXIDX1");
        if (h.u32() != 1) throw ParseError("index.bin of another format version");
        h.u32(), h.u64();
        nfiles_ = h.u32(), ntex_ = h.u32(), nmips_ = h.u32(), nframes_ = h.u32(), npacks_ = h.u32(), nstr_ = h.u32();
        for (uint64_t& o : off_) o = h.u64();
        if (h.u16() != 64 || h.u16() != 128 || h.u16() != 16 || h.u16() != 32) throw ParseError("index.bin's record sizes not this reader's");
        h.view(off_[1], 128ull * ntex_), h.view(off_[2], 16ull * nmips_), h.view(off_[3], 32ull * nframes_), h.view(off_[4], nstr_);
    } catch (const ParseError& e) {
        error = dir + "/index.bin: " + e.what();
        return false;
    }
    for (uint32_t i = 0; i < npacks_; i++) {
        char p[32];
        std::snprintf(p, sizeof p, "/pack_%03u.bin", i);
        packs_.push_back(std::fopen((dir + p).c_str(), "rb"));
    }
    while (nbucket_ < ntex_ * 2) nbucket_ <<= 1;
    bucket_.assign(nbucket_, 0), next_.assign(ntex_ + 1, 0);
    const Reader idx(idx_.data(), idx_.size());
    const char* str = (const char*)idx_.data() + off_[4];
    for (uint32_t i = 0; i < ntex_; i++) {
        const Rec r = rec_at(idx.at(off_[1], 128, i));
        if (r.status || r.name_off + (uint64_t)r.name_len > nstr_) continue;
        const uint32_t b = name_hash(str + r.name_off, r.name_len) & (nbucket_ - 1);
        next_[i + 1] = bucket_[b];
        bucket_[b] = i + 1;
    }
    return true;
}

bool TexStore::find(const std::string& name, uint32_t& rec) const {
    if (!ntex_) return false;
    const Reader idx(idx_.data(), idx_.size());
    const char* str = (const char*)idx_.data() + off_[4];
    for (uint32_t e = bucket_[name_hash(name.data(), name.size()) & (nbucket_ - 1)]; e; e = next_[e]) {
        const Rec r = rec_at(idx.at(off_[1], 128, e - 1));
        if (r.name_len == name.size() && !std::memcmp(str + r.name_off, name.data(), name.size())) {
            rec = e - 1;
            return true;
        }
    }
    return false;
}

bool TexStore::desc(uint32_t rec, TexDesc& d) const {
    if (rec >= ntex_) return false;
    const Reader idx(idx_.data(), idx_.size());
    const Rec r = rec_at(idx.at(off_[1], 128, rec));
    if (!r.vk_format || !r.mips) return false;
    d.format = (VkFormat)r.vk_format;
    d.view = (VkImageViewType)r.view;
    d.width = std::max(1u, r.w), d.height = std::max(1u, r.h), d.layers = std::max(1u, r.layers), d.mips = r.mips;
    d.raw_size = r.raw;
    // (the view's swizzle: the BNTX's channel sources (0 zero, 1 one, 2..5 R..A), each read through the store's map (a
    // VkComponentSwizzle per channel of the stored image), as renderer/vk_image.cpp image_swizzle composes them)
    auto one = [&](uint8_t src) {
        VkComponentSwizzle c = src == 0 ? VK_COMPONENT_SWIZZLE_ZERO : src == 1 ? VK_COMPONENT_SWIZZLE_ONE
                             : src <= 5 ? (VkComponentSwizzle)(VK_COMPONENT_SWIZZLE_R + (src - 2)) : VK_COMPONENT_SWIZZLE_IDENTITY;
        if (c >= VK_COMPONENT_SWIZZLE_R && c <= VK_COMPONENT_SWIZZLE_A) c = (VkComponentSwizzle)r.map[c - VK_COMPONENT_SWIZZLE_R];
        return c;
    };
    d.swizzle = {one(r.sel[0]), one(r.sel[1]), one(r.sel[2]), one(r.sel[3])};
    // (mip record 16 bytes: u64 offset in the raw data, u32 bytes of one layer)
    d.mips_at.clear();
    for (uint32_t m = 0; m < r.mips; m++) {
        Reader mr = idx.at(off_[2], 16, r.mip_first + m);
        const uint64_t off = mr.u64();
        d.mips_at.push_back({off, mr.u32()});
    }
    return true;
}

bool TexStore::read(uint32_t rec, std::vector<uint8_t>& out) const {
    if (rec >= ntex_) return false;
    const Reader idx(idx_.data(), idx_.size());
    const Rec r = rec_at(idx.at(off_[1], 128, rec));
    out.assign(r.raw, 0);
    // (the frames read in order, then decompressed on several threads when there are a few: most of a map's texture
    // bytes are in textures of 3 to 219 frames, and zstd was most of a map's load time)
    struct Frame {
        std::vector<uint8_t> z;
        uint64_t raw_off;
        uint32_t raw_size;
    };
    std::vector<Frame> frames(r.fr_n);
    for (uint32_t i = 0; i < r.fr_n; i++) {
        // (frame record 32 bytes: u16 pack, pad, u32 compressed size, u64 offset in the pack, u64 offset and u32 size in
        // the texture's raw data)
        Reader f = idx.at(off_[3], 32, r.fr_first + i);
        const uint16_t pack = f.u16();
        f.u16();
        const uint32_t csize = f.u32();
        const uint64_t off = f.u64();
        Frame& fr = frames[i];
        fr.raw_off = f.u64(), fr.raw_size = f.u32();
        FILE* pf = pack < packs_.size() ? (FILE*)packs_[pack] : nullptr;
        fr.z.resize(csize);
        if (!pf || fr.raw_off + fr.raw_size > r.raw || fseeko(pf, (off_t)off, SEEK_SET) || std::fread(fr.z.data(), 1, csize, pf) != csize) return false;
    }
    std::atomic<uint32_t> next{0};
    std::atomic<bool> ok{true};
    auto work = [&]() {
        ZSTD_DCtx* dc = ZSTD_createDCtx();
        for (uint32_t i; ok && (i = next++) < frames.size();) {
            const Frame& fr = frames[i];
            const size_t n = ZSTD_decompressDCtx(dc, out.data() + fr.raw_off, fr.raw_size, fr.z.data(), fr.z.size());
            if (ZSTD_isError(n) || n != fr.raw_size) ok = false;
        }
        ZSTD_freeDCtx(dc);
    };
    const uint32_t threads = std::min<uint32_t>(std::max(1u, std::thread::hardware_concurrency()), std::min<uint32_t>(8, r.fr_n)) - 1;
    std::vector<std::thread> pool;
    for (uint32_t t = 0; t < threads; t++) pool.emplace_back(work);
    work();
    for (std::thread& t : pool) t.join();
    return ok;
}

}  // namespace hr
