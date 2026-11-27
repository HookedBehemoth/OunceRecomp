// Compares hr/port/vfx/gsys_cull.cpp (with cull/occluder_sphere.cpp) with the engine's vfx_gsys_eset_cull 0x82bf1020
// from emu.py: the result and the mode 1 / 2 rectangle hook calls (arguments bitwise; the rectangles replayed). The
// region is mapped at the engine's addresses; V's occluder is built from V+0x608 as the adapter would. No masks.
// Build and run: hr/port/tests/run.sh vfx_gsys_cull [seed]
#include <sys/mman.h>

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/vfx/gsys_cull.h"

using namespace hr::port;
using namespace hr::port::vfx;

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x8000;
constexpr uintptr_t ESET = 0x0000, EI = 0x400, O = 0x4000, DEFF = 0x5f00, GSYSF = 0x5f80;
constexpr uintptr_t V = O - 0x608;
uint8_t* const R = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class T> T at(const uint8_t* p, size_t off) { T v; std::memcpy(&v, p + off, sizeof v); return v; }
std::vector<std::vector<uint32_t>> g_ev, g_want;
void replay_rect(cull::OccluderRect& rect) {
    const size_t i = g_ev.size() - 1;
    if (i < g_want.size() && g_want[i].size() >= 4) {
        const uint32_t* w = g_want[i].data() + g_want[i].size() - 4;
        rect.x0 = (int32_t)w[0], rect.y0 = (int32_t)w[1], rect.x1 = (int32_t)w[2], rect.y1 = (int32_t)w[3];
    }
    for (int32_t x : {rect.x0, rect.y0, rect.x1, rect.y1}) g_ev[i].push_back((uint32_t)x);
}

std::vector<cull::OccluderDepthCell> g_dc;
std::vector<cull::OccluderPyramidCell> g_pc;
std::vector<cull::OccluderLevel> g_lv;
cull::Occluder g_o;

struct Hooks : VfxGsysHooks {
    const cull::Occluder& view_occluder(const VfxCullView* v) override {
        const uint8_t* o = reinterpret_cast<const uint8_t*>(v) + 0x608;
        if (o != R + O) std::puts("occluder address");
        g_o = {};
        g_o.flags = at<uint32_t>(o, 0);
        g_o.projection = o + 0x5a0;
        g_o.depth_row_stride = at<int32_t>(o, 0x5c0);
        g_o.depth_floor = at<float>(o, 0x5c8);
        g_o.grid_nx_minus_1 = at<uint16_t>(o, 0x5d0), g_o.grid_ny_minus_1 = at<uint16_t>(o, 0x5d2);
        for (int i = 0; i < 2; i++)
            g_o.projection_scale[i] = at<float>(o, 0x5d4 + 4 * i), g_o.projection_offset[i] = at<float>(o, 0x5dc + 4 * i);
        g_o.skip_depth = at<float>(o, 0x6a0);
        g_o.pyramid_cell_count = at<uint32_t>(o, 0x6b0);
        g_o.level_count = at<uint32_t>(o, 0x6c0);
        g_o.top_level = o[0x6da];
        g_o.projection_mode = static_cast<cull::OccluderProjection>(o[0x6de]);
        const uint8_t* dc = at<const uint8_t*>(o, 0x668);
        const uint8_t* pc = at<const uint8_t*>(o, 0x6b8);
        const uint8_t* lv = at<const uint8_t*>(o, 0x6c8);
        g_dc.resize(80), g_pc.resize(64), g_lv.resize(4);
        for (size_t j = 0; j < g_dc.size(); j++) g_dc[j].far_depth = at<float>(dc, 8 * j), g_dc[j].bits = dc[8 * j + 7];
        for (size_t j = 0; j < g_pc.size(); j++)
            g_pc[j].far_depth = at<float>(pc, 12 * j), g_pc[j].near_depth = at<float>(pc, 12 * j + 4),
            g_pc[j].undecided = pc[12 * j + 8];
        for (size_t j = 0; j < g_lv.size(); j++)
            g_lv[j].row_stride = at<uint16_t>(lv, 6 * j), g_lv[j].first_cell = at<uint16_t>(lv, 6 * j + 4);
        g_o.depth_cells = g_dc.data(), g_o.pyramid_cells = g_pc.data(), g_o.levels = g_lv.data();
        return g_o;
    }
    const float* renderer_param(const VfxRenderer*, const char*, int32_t) override { std::puts("unexpected"); return nullptr; }
};
}  // namespace

namespace hr::port::cull {
void cull_occluder_rect_mode1(const void* projection, OccluderRect& rect, const float v[3]) {
    g_ev.push_back({projection == R + V + 0xba8 ? 1u : 0xdeadu, std::bit_cast<uint32_t>(v[0]), std::bit_cast<uint32_t>(v[1]),
                    std::bit_cast<uint32_t>(v[2])});
    replay_rect(rect);
}
void cull_occluder_rect_mode2(const void* projection, OccluderRect& rect, const float v[3], const float rxyz[3]) {
    g_ev.push_back({projection == R + V + 0xba8 ? 2u : 0xdeadu, std::bit_cast<uint32_t>(v[0]), std::bit_cast<uint32_t>(v[1]),
                    std::bit_cast<uint32_t>(v[2]), std::bit_cast<uint32_t>(rxyz[0]), std::bit_cast<uint32_t>(rxyz[1]),
                    std::bit_cast<uint32_t>(rxyz[2])});
    replay_rect(rect);
}
}  // namespace hr::port::cull

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(R, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != R) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0;
    Hooks hooks;
    VfxGsysGlobals g;
    g.gsys = R + GSYSF - 0x300;
    g.defaults = R + DEFF - 0x13c;
    std::vector<uint8_t> before(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        rd(R, SIZE);
        std::memcpy(before.data(), R, SIZE);
        const uint32_t present = rd32();
        g_want.resize(rd32());
        for (auto& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        const uint32_t want = rd32();
        g_ev.clear();
        const bool got = vfx_gsys_eset_cull(present & 1 ? reinterpret_cast<const VfxEmitterSet*>(R + ESET) : nullptr,
                                            present & 2 ? reinterpret_cast<const VfxEsetInfo*>(R + EI) : nullptr, g, hooks);
        const bool eb = g_ev != g_want, rb = (uint32_t)got != want, mb = std::memcmp(R, before.data(), SIZE) != 0;
        if (eb || rb || mb) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u: port %d engine %u%s%s\n", c, got, want, eb ? " events" : "", mb ? " memory" : "");
                for (size_t i = 0; eb && i < g_ev.size() + g_want.size(); i++) {
                    const auto* e = i < g_ev.size() ? &g_ev[i] : &g_want[i - g_ev.size()];
                    std::printf("  %s:", i < g_ev.size() ? "port" : "engine");
                    for (uint32_t x : *e) std::printf(" %x", x);
                    std::printf("\n");
                }
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
