// Runs hr/port/render/cull_cpu_shapes.cpp's ubo_material_copy_write (with block/param_dirty.cpp's spread and write and
// block/param_convert.cpp's plain copy) on the cases emu.py wrote and compares with the engine's: the dirty state's
// masks, flags and copy bits, the four mapped buffers' bytes and the map / flush log, bitwise.
// Run: hr/port/tests/run.sh material_copy_write
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/render/cull_cpu_shapes.h"

using namespace hr::port;

namespace {

constexpr int kNB = 4, kDsz = 0x400;
constexpr uint64_t kNvn0 = 0x5000;

struct LogEntry {
    uint32_t kind;
    uint64_t a, b, c;
    bool operator==(const LogEntry&) const = default;
};
std::vector<LogEntry> g_log;
uint8_t g_dst[kNB * kDsz];

}  // namespace

namespace hr::port::render {
uint8_t* nvn_buffer_map(uint64_t nvn) {
    g_log.push_back({0, nvn, 0, 0});
    if (nvn - kNvn0 >= (uint64_t)kNB) std::abort();
    return g_dst + kDsz * (nvn - kNvn0);
}
void nvn_buffer_flush_mapped_range(uint64_t nvn, uint64_t off, uint64_t size) { g_log.push_back({1, nvn, off, size}); }
}  // namespace hr::port::render

namespace hr::port::block {
// (the cases have converter 0 only)
uint32_t call_unknown_param_converter(uint64_t, uint8_t*, const uint8_t*, const void*, uint64_t) { std::abort(); }
}  // namespace hr::port::block

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint32_t copy, nparams;
        uint64_t block_size;
        int32_t copy_count, words, unk18;
        uint8_t flags, copy_dirty, table_null, x_null;
        uint16_t always;
        rd(&copy, 4); rd(&block_size, 8); rd(&copy_count, 4); rd(&words, 4); rd(&unk18, 4); rd(&flags, 1);
        rd(&copy_dirty, 1); rd(&always, 2); rd(&nparams, 4); rd(&table_null, 1); rd(&x_null, 1);
        uint32_t shared[4], copies[32], smask[2];
        rd(shared, sizeof shared); rd(copies, sizeof copies); rd(smask, sizeof smask);
        std::vector<int32_t> offs(64);
        std::vector<block::ParamRecord> recs(64);
        for (uint32_t i = 0; i < 64; i++) {
            uint16_t vo; uint8_t t;
            rd(&offs[i], 4); rd(&vo, 2); rd(&t, 1);
            recs[i].converter = 0; recs[i].value_offset = vo; recs[i].type = t;
        }
        uint8_t vals[kDsz], bflags[kNB];
        rd(vals, sizeof vals); rd(bflags, sizeof bflags); rd(g_dst, sizeof g_dst);
        uint32_t e_shared[4], e_copies[32];
        uint8_t e_fl[2], e_dst[kNB * kDsz];
        rd(e_shared, sizeof e_shared); rd(e_copies, sizeof e_copies); rd(e_fl, 2); rd(e_dst, sizeof e_dst);
        uint32_t nlog;
        rd(&nlog, 4);
        std::vector<LogEntry> e_log(nlog);
        for (auto& e : e_log) { rd(&e.kind, 4); rd(&e.a, 8); rd(&e.b, 8); rd(&e.c, 8); }

        block::ParamTable x;
        x.records = recs.data();
        x.count = (uint16_t)nparams;
        const block::ParamTable* px = x_null ? nullptr : &x;
        block::MaterialShading m;
        m.table = table_null ? nullptr : &px;
        m.block_offsets = offs.data();
        m.shared_mask = smask;
        m.always_write = always;
        block::GfxBuffer bufs[kNB];
        for (int k = 0; k < kNB; k++) { bufs[k].flags = bflags[k]; bufs[k].nvn_buffer = kNvn0 + k; }
        block::Material mat;
        mat.shading = &m;
        mat.dirty.shared = shared;
        mat.dirty.copies = copies;
        mat.dirty.copy_count = copy_count;
        mat.dirty.words = words;
        mat.dirty.unk_18 = unk18;
        mat.dirty.flags = flags;
        mat.dirty.copy_dirty = copy_dirty;
        mat.buffers = bufs;
        mat.values = vals;
        mat.block_size = block_size;
        mat.unk_68 = 0x1234;
        g_log.clear();
        render::ubo_material_copy_write(mat, copy);

        const bool ok = !std::memcmp(shared, e_shared, sizeof shared) && !std::memcmp(copies, e_copies, sizeof copies) &&
                        mat.dirty.flags == e_fl[0] && mat.dirty.copy_dirty == e_fl[1] &&
                        !std::memcmp(g_dst, e_dst, sizeof g_dst) && g_log == e_log;
        if (!ok && bad++ < 10) std::printf("case %u differs (copy %u, params %u)\n", ci, copy, nparams);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
