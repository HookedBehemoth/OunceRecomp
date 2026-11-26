// A map's baked light probes (probes.h).
#include "probes.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hr {

namespace {

constexpr uint64_t kGranule = 64 * 1024;
uint64_t granules(uint64_t n) { return (n + kGranule - 1) / kGranule * kGranule; }

uint32_t u32_at(const std::vector<uint8_t>& b, uint64_t at) {
    uint32_t v = 0;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}

// (half to float; |h| below the smallest normal (exponent 0) to a zero of its sign: the game's GPU copy, C)
float half_flush(uint16_t h) {
    const uint32_t sign = (uint32_t)(h & 0x8000) << 16, e = (h >> 10) & 0x1f, m = h & 0x3ff;
    uint32_t bits;
    if (e == 0) bits = sign;
    else if (e == 31) bits = sign | 0x7f800000 | (m << 13);
    else bits = sign | ((e + 112) << 23) | (m << 13);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

// One cell's block as the files hold it: u32 n, n^3 records of 0x30 (8 u32 corner indices, float4 offset / size), a
// 0x20 tail (u32 4, u32 probe count, zeros), count probes of 72 bytes (float3, u32 w, 28 halves)
struct Block {
    const std::vector<uint8_t>* file = nullptr;
    uint64_t recs = 0, probes = 0;   // (byte offsets in file)
    uint32_t n = 0, count = 0;
    int lod = 3;                     // (0-2 a .bkprb, 3 the resident)
};

constexpr uint32_t kRecord = 0x30, kProbeFile = 72, kBrick = 32, kProbe = 128, kTail = 0x20;

// The block at at (n first); false: past the file or out of range (why)
bool parse_block(const std::vector<uint8_t>& f, uint64_t at, Block& b, uint64_t& end, std::string& why) {
    if (at + 4 > f.size()) return why = "no block header", false;
    b.file = &f, b.n = u32_at(f, at);
    if (b.n == 0 || b.n > 32) return why = "brick grid " + std::to_string(b.n), false;
    b.recs = at + 4;
    const uint64_t tail = b.recs + (uint64_t)b.n * b.n * b.n * kRecord;
    if (tail + kTail > f.size()) return why = "records past the file", false;
    b.count = u32_at(f, tail + 4);
    if (u32_at(f, tail) != 4) return why = "tail word " + std::to_string(u32_at(f, tail)), false;
    if (b.count > 65536) return why = "probe count " + std::to_string(b.count) + " past the u16 indices", false;
    b.probes = tail + kTail;
    end = b.probes + (uint64_t)b.count * kProbeFile;
    if (end > f.size()) return why = "probes past the file", false;
    return true;
}

}  // namespace

bool Probes::load(Device& dev, Pool& pool, Assets& assets, const std::string& map, const float* eye, std::string& error) {
    unload();
    dev_ = &dev, pool_ = &pool;
    const std::string dir = "Bake/Probe/Scene/" + map + "/";
    std::vector<uint8_t> meta, res;
    std::string why;
    if (!assets.romfs->read(dir + "meta.bkprmb.zs", meta, &why)) return notes.push_back("no probe files (" + dir + ")"), true;
    if (!assets.romfs->read(dir + "resident.bkprcb.zs", res, &why)) return error = dir + "resident.bkprcb: " + why, false;
    // (meta: version 2; +0x10 origin xyz, cell size; +0x20 dims xyz, the finest n)
    if (meta.size() < 0x40 || u32_at(meta, 0) != 2) return error = dir + "meta.bkprmb: not version 2", false;
    float origin[3], cell = 0;
    std::memcpy(origin, meta.data() + 0x10, 12), std::memcpy(&cell, meta.data() + 0x1c, 4);
    const uint32_t dims[3] = {u32_at(meta, 0x20), u32_at(meta, 0x24), u32_at(meta, 0x28)};
    const uint64_t cells = (uint64_t)dims[0] * dims[1] * dims[2];
    if (!(cell > 0) || cells == 0 || cells > 4096) return error = dir + "meta.bkprmb: grid out of range", false;
    // (resident: version 2, +0x10 the cell count, from +0x20 the blocks in x, y, z order)
    if (res.size() < 0x20 || u32_at(res, 0) != 2 || u32_at(res, 0x10) != cells)
        return error = dir + "resident.bkprcb: not version 2 or its cell count differs from the meta's", false;
    std::vector<Block> pick(cells);
    uint64_t at = 0x20;
    for (uint64_t c = 0; c < cells; c++)
        if (!parse_block(res, at, pick[c], at, why)) return error = dir + "resident.bkprcb: cell " + std::to_string(c) + ": " + why, false;
    // (the levels: L = min(meta +0x34, +0x30) (f_80a9e1a0 0x80a9e384: object +4, with the object's first byte clear;
    // 4 in every map read), the resident is level L - 1 (f_80711570); per cell the finest level its files hold at
    // meta +0x80 + 16 cell (f_80a9e1a0 copies them to object +0x1a8; 3 = the resident only))
    if (meta.size() < 0x80 + 16 * cells) return error = dir + "meta.bkprmb: no per-cell records", false;
    const uint32_t levels = std::min(u32_at(meta, 0x34), u32_at(meta, 0x30));
    if (levels < 1 || levels > 4) return error = dir + "meta.bkprmb: " + std::to_string(levels) + " levels", false;
    // (the level each cell wants, f_82d03520 (the streaming object's update, vtable slot 2): the eye's cell
    // clamp(trunc((eye - origin) / size), 0, dims - 1); per cell its Chebyshev distance d to it, the first k in
    // 1..L-1 with d <= k gives level k - 1, else L - 1. f_80841840 then loads each level l >= the wanted one, and the
    // loader (f_80710d90 0x80711114) reads X_Y_Z_max(l, the cell's finest).bkprb: the finest held is max(wanted, finest).
    // UNTRACED: the other branch of f_82d03520 (object +0x39 set from the manager's +0x3f8: a fixed reach for cells
    // 84..94); no eye: every cell level 0)
    int ec[3] = {0, 0, 0};
    for (int k = 0; k < 3; k++) {
        const float t = eye ? (eye[k] - origin[k]) * (1.0f / cell) : 0.0f;
        const int i = std::isfinite(t) ? (int)std::clamp(t, -1e9f, 1e9f) : 0;
        ec[k] = std::clamp(i, 0, (int)dims[k] - 1);
    }
    std::vector<std::vector<uint8_t>> files;
    files.reserve(cells);
    uint32_t kept[4] = {0, 0, 0, 0};
    for (uint32_t z = 0; z < dims[2]; z++)
        for (uint32_t y = 0; y < dims[1]; y++)
            for (uint32_t x = 0; x < dims[0]; x++) {
                const uint64_t c = x + (uint64_t)dims[0] * (y + (uint64_t)dims[1] * z);
                const int d = !eye ? 0 : std::max({std::abs((int)x - ec[0]), std::abs((int)y - ec[1]), std::abs((int)z - ec[2])});
                uint32_t want = levels - 1;
                for (uint32_t k = 1; k < levels; k++)
                    if (d <= (int)k) {
                        want = k - 1;
                        break;
                    }
                const uint32_t lod = std::max(want, u32_at(meta, 0x80 + 16 * c));
                if (lod >= levels - 1) {
                    kept[levels - 1]++;
                    continue;   // (the resident's block)
                }
                const std::string rel = dir + "X" + std::to_string(x) + "_Y" + std::to_string(y) + "_Z" + std::to_string(z) + "_" + std::to_string(lod) + ".bkprb.zs";
                std::vector<uint8_t> f;
                if (!assets.romfs->read(rel, f, &why)) return error = rel + ": " + why + " (the meta lists it)", false;
                if (f.size() < 0x14 || u32_at(f, 0) != 2) return error = rel + ": not version 2", false;
                files.push_back(std::move(f));
                Block b;
                uint64_t end = 0;
                if (!parse_block(files.back(), 0x10, b, end, why)) return error = rel + ": " + why, false;
                b.lod = (int)lod;
                pick[c] = b, kept[lod]++;
            }
    uint64_t bricks = 0, probes = 0;
    for (const Block& b : pick) bricks += (uint64_t)b.n * b.n * b.n, probes += b.count;
    const uint64_t at_d = granules(0x80 + 16 * cells), at_e = at_d + granules(bricks * kBrick), size = at_e + granules(std::max<uint64_t>(probes, 1) * kProbe);
    if (!dev.make_buffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true, data_)) return error = "probes: no buffer", false;
    uint8_t* m = data_.map;
    std::memset(m, 0, size);
    const uint32_t strides[3] = {16, kBrick, kProbe};
    std::memcpy(m, strides, sizeof strides);
    std::memcpy(m + 0x40, meta.data(), 0x40);
    uint32_t brick = 0, probe = 0, clamped = 0;
    for (uint64_t c = 0; c < cells; c++) {
        const Block& b = pick[c];
        const uint32_t cr[4] = {brick, b.n, probe, b.count};
        std::memcpy(m + 0x80 + 16 * c, cr, 16);
        const std::vector<uint8_t>& f = *b.file;
        for (uint64_t r = 0; r < (uint64_t)b.n * b.n * b.n; r++, brick++) {
            const uint8_t* src = f.data() + b.recs + r * kRecord;
            uint8_t* dst = m + at_d + (uint64_t)brick * kBrick;
            for (int k = 0; k < 8; k++) {
                uint32_t i = 0;
                std::memcpy(&i, src + 4 * k, 4);
                if (b.count == 0) i = 0;
                else if (i >= b.count) i = b.count - 1, clamped++;
                const uint16_t h = (uint16_t)i;
                std::memcpy(dst + 2 * k, &h, 2);
            }
            std::memcpy(dst + 16, src + 32, 16);
        }
        for (uint32_t p = 0; p < b.count; p++, probe++) {
            const uint8_t* src = f.data() + b.probes + (uint64_t)p * kProbeFile;
            uint8_t* dst = m + at_e + (uint64_t)probe * kProbe;
            std::memcpy(dst, src, 16);
            for (int k = 0; k < 28; k++) {
                uint16_t h = 0;
                std::memcpy(&h, src + 16 + 2 * k, 2);
                const float v = half_flush(h);
                std::memcpy(dst + 16 + 4 * k, &v, 4);
            }
        }
    }
    guest_ = pool.map_storage(data_);
    const uint64_t ptr[5] = {guest_, guest_ + 0x40, guest_ + 0x80, guest_ + at_d, guest_ + at_e};
    std::memcpy(table, ptr, sizeof ptr);
    notes.push_back(map + ": grid " + std::to_string(dims[0]) + "x" + std::to_string(dims[1]) + "x" + std::to_string(dims[2]) + ", cells at LOD 0 " +
                    std::to_string(kept[0]) + ", LOD 1 " + std::to_string(kept[1]) + ", LOD 2 " + std::to_string(kept[2]) + ", resident " + std::to_string(kept[3]) +
                    " (eye cell " + std::to_string(ec[0]) + " " + std::to_string(ec[1]) + " " + std::to_string(ec[2]) + "); " + std::to_string(bricks) + " bricks, " +
                    std::to_string(probes) + " probes, " + std::to_string(size >> 10) + " KB" +
                    (clamped ? "; " + std::to_string(clamped) + " corner indices clamped" : std::string()));
    return true;
}

void Probes::unload() {
    if (data_.buffer) pool_->unmap_storage(guest_, data_.size), dev_->free_buffer(data_);
    data_ = {}, guest_ = 0;
    std::memset(table, 0, sizeof table);
    notes.clear();
}

}  // namespace hr
