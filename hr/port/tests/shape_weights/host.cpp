// Runs hr/port/block/shape_weights.cpp's shape_weights_write on the cases emu.py wrote and compares with the engine's:
// the buffer regions after the run (outputs and sources) and the map / invalidate / flush log, bitwise.
// Run: hr/port/tests/run.sh shape_weights
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/block/shape_weights.h"

using namespace hr::port::block;

namespace {

constexpr int kNBI = 5, kNC = 3, kNBX = 80, kNA = 8, kNK = 5, kRsz = 0x400;
constexpr int kNReg = kNBI * kNC + kNBI;
constexpr uint64_t kNvn0 = 0x1000;

struct LogEntry {
    uint32_t kind;
    uint64_t nvn, off, size;
    bool operator==(const LogEntry&) const = default;
};
std::vector<LogEntry> g_log;
uint8_t g_reg[kNReg * kRsz];

}  // namespace

namespace hr::port::block {
uint8_t* shape_weights_map(uint64_t nvn) {
    g_log.push_back({0, nvn, 0, 0});
    if (nvn - kNvn0 >= (uint64_t)kNReg) std::abort();
    return g_reg + kRsz * (nvn - kNvn0);
}
void shape_weights_invalidate(uint64_t nvn, uint64_t off, uint64_t size) { g_log.push_back({1, nvn, off, size}); }
void shape_weights_flush(uint64_t nvn, uint64_t off, uint64_t size) { g_log.push_back({2, nvn, off, size}); }
void shape_weights_unexpected(uint32_t) { std::abort(); }
}  // namespace hr::port::block

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint8_t flags, nkeys, nb, bidx[kNBI], present[kNBI], out_flags[kNBI][kNC], src_flags[kNBI];
        uint32_t copy, count, sizes[kNBI];
        int32_t strides[kNBI];
        rd(&flags, 1); rd(&copy, 4); rd(&nkeys, 1); rd(&nb, 1); rd(&count, 4);
        rd(bidx, sizeof bidx); rd(present, sizeof present); rd(out_flags, sizeof out_flags); rd(src_flags, sizeof src_flags);
        rd(sizes, sizeof sizes); rd(strides, sizeof strides);
        VertexAttr attrs[kNA];
        for (auto& a : attrs) {
            uint8_t js;
            rd(&a.format, 4); rd(&a.offset, 2); rd(&js, 1);
            a.buffer = bidx[js];
        }
        uint8_t table[20 * kNK];
        float weights[4];
        rd(table, sizeof table); rd(weights, sizeof weights); rd(g_reg, sizeof g_reg);
        std::vector<uint8_t> e_reg(sizeof g_reg);
        rd(e_reg.data(), e_reg.size());
        uint32_t nlog;
        rd(&nlog, 4);
        std::vector<LogEntry> e_log(nlog);
        for (auto& e : e_log) { rd(&e.kind, 4); rd(&e.nvn, 8); rd(&e.off, 8); rd(&e.size, 8); }

        // the per-buffer-index tables (unlisted indices: null / 0, as in emu.py's zeroed region)
        GfxBuffer outs[kNBI][kNC], srcs[kNBI];
        const GfxBuffer* out_ptr[kNBX] = {};
        const GfxBuffer* src_ptr[kNBX] = {};
        uint32_t size_of[kNBX] = {};
        int32_t stride_of[kNBX] = {};
        for (int j = 0; j < kNBI; j++) {
            for (int c = 0; c < kNC; c++) { outs[j][c].flags = out_flags[j][c]; outs[j][c].nvn_buffer = kNvn0 + j * kNC + c; }
            srcs[j].flags = src_flags[j];
            srcs[j].nvn_buffer = kNvn0 + kNBI * kNC + j;
            if (present[j]) out_ptr[bidx[j]] = outs[j];
            src_ptr[bidx[j]] = &srcs[j];
            size_of[bidx[j]] = sizes[j];
            stride_of[bidx[j]] = strides[j];
        }
        ShapeVertexData vd;
        vd.attrs = attrs;
        vd.sources = src_ptr;
        vd.sizes = size_of;
        vd.strides = stride_of;
        vd.buffer_count = nb;
        vd.vertex_count = count;
        ShapeWeightsRes res;
        res.vertex = &vd;
        res.key_table = table;
        res.key_count = nkeys;
        ShapeWeightsItem item;
        item.res = &res;
        item.flags = flags;
        item.weights = weights;
        item.outputs = out_ptr;
        g_log.clear();
        shape_weights_write(item, copy);

        const bool ok = !std::memcmp(g_reg, e_reg.data(), sizeof g_reg) && g_log == e_log;
        if (!ok && bad++ < 10) {
            int first = -1;
            for (size_t i = 0; i < sizeof g_reg; i++) if (g_reg[i] != e_reg[i]) { first = (int)i; break; }
            std::printf("case %u differs (keys %u, count %u, first byte %d, log %zu / %zu)\n", ci, nkeys, count, first,
                        g_log.size(), e_log.size());
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
