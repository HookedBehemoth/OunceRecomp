// Compares hr/port/vfx/gsys_pass_switch.cpp with the engine's vfx_gsys_renderer_pass_switch 0x8003bf90 from emu.py:
// ri.renderer_pass after (the only store the engine makes besides its stack) and the renderer parameter lookups (the renderer, the
// length, the name; the result pointer replayed). The regions are mapped at the engine's addresses. No masks.
// Build and run: hr/port/tests/run.sh vfx_gsys_pass_switch [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/vfx/gsys_pass_switch.h"

using namespace hr::port::vfx;

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x4000, G = 0x11000000;
constexpr uintptr_t REND = 0x0000, RI = 0x800;
constexpr uintptr_t GA = 0x300, GAN = 0x110, GB = 0xf2d0, GBN = 0x20;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
uint8_t* const GP = reinterpret_cast<uint8_t*>(G);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
std::vector<std::vector<uint32_t>> g_ev, g_want;

struct Hooks : VfxGsysHooks {
    const hr::port::cull::Occluder& view_occluder(const VfxCullView*) override { std::puts("unexpected"); std::exit(2); }
    const float* renderer_param(const VfxRenderer* r, const char* name, int32_t length) override {
        const size_t i = g_ev.size();
        const uint32_t v = i < g_want.size() && g_want[i].size() == 5 ? g_want[i][4] : 0;
        g_ev.push_back({1u, (uint32_t)(reinterpret_cast<uintptr_t>(r) - DATA), (uint32_t)length,
                        std::strcmp(name, "NSurface/AfterDofAutoSwitchDist") == 0 ? 1u : 0u, v});
        return v ? reinterpret_cast<const float*>(DATA + v) : nullptr;
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    if (mmap(GP, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != GP) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0;
    Hooks hooks;
    VfxGsysGlobals g;
    g.gsys = GP;
    std::vector<uint8_t> before(SIZE);
    for (uint32_t c = 0; c < n; c++) {
        rd(D, SIZE), rd(GP + GA, GAN), rd(GP + GB, GBN);
        g_want.resize(rd32());
        for (auto& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        const uint32_t want = rd32();
        g_ev.clear();
        auto& ri = *reinterpret_cast<VfxRenderInfo*>(D + RI);
        vfx_gsys_renderer_pass_switch(reinterpret_cast<const VfxRenderer*>(D + REND), ri, g, hooks);
        uint32_t got;
        std::memcpy(&got, D + RI + 0xa8, 4);
        const bool eb = g_ev != g_want, rb = got != want;
        if (eb || rb) {
            bad++;
            if (shown++ < 8) std::printf("case %u: port %u engine %u%s\n", c, got, want, eb ? " events" : "");
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
