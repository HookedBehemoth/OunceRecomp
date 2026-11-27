// Compares hr/port/env/rendering_mode.cpp with the engine's scene_rendering_mode_apply 0x80ea2840 (and its tail call)
// from emu.py: the hook calls in order (arguments bitwise; the engine's results replayed) and the whole region after
// the call. The region is mapped at the engine's addresses; the layout is emu.py's. No masks.
// Build and run: hr/port/tests/run.sh rendering_mode [seed]
#include <sys/mman.h>

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/env/rendering_mode.h"

using namespace hr::port::env;

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x8000;
constexpr uintptr_t S = 0x0000, GSYSF = 0x56c0, ROOTF = 0x56d0, GFXF = 0x56e0, OWNER = 0x5700;
uint8_t* const R = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
std::vector<std::vector<uint32_t>> g_ev, g_want;
uint32_t rel(const void* p) { return p ? (uint32_t)(reinterpret_cast<uintptr_t>(p) - DATA) : 0; }
/// the engine's result of the call being logged (the last word of its event)
uint32_t replay() {
    const size_t i = g_ev.size() - 1;
    return i < g_want.size() && !g_want[i].empty() ? g_want[i].back() : 0;
}
template <class T> T* ptr(uint32_t r) { return r ? reinterpret_cast<T*>(DATA + r) : nullptr; }
uint32_t name_id(const char* n) {
    if (!std::strcmp(n, "p_dynamic_exposure")) return 1;
    if (!std::strcmp(n, "p_dynamic_cloud_ratio")) return 2;
    if (!std::strcmp(n, "p_dynamic_depth_shadow_off")) return 3;
    if (!std::strcmp(n, "p_dynamic_depth_shadow_scale")) return 4;
    return 0xdead;
}

struct Hooks : RenderingModeHooks {
    void lock(void* m) override { g_ev.push_back({m == R + S + 0xcf8 ? 1u : 0xdeadu}); }
    void unlock(void* m) override { g_ev.push_back({m == R + S + 0xcf8 ? 2u : 0xdeadu}); }
    int32_t param_find(RmParamSet* o, int32_t ctx, const char* name) override {
        g_ev.push_back({3, rel(o), (uint32_t)ctx, name_id(name), 0});
        g_ev.back().back() = replay();
        return (int32_t)g_ev.back().back();
    }
    void param_set(RmParamSet* o, int32_t ctx, int32_t idx, float v) override {
        g_ev.push_back({4, rel(o), (uint32_t)ctx, (uint32_t)idx, std::bit_cast<uint32_t>(v)});
    }
    int32_t view_count(RmModelScene* l) override {
        g_ev.push_back({5, rel(l), 0});
        g_ev.back().back() = replay();
        return (int32_t)g_ev.back().back();
    }
    const float* cube_far_param(const void* node) override {
        const uint64_t a = reinterpret_cast<uintptr_t>(node);
        g_ev.push_back({6, (uint32_t)a, (uint32_t)(a >> 32), 0});
        g_ev.back().back() = replay();
        return ptr<const float>(g_ev.back().back());
    }
    const uint8_t* handle_acquire(const uint8_t* owner_38) override {
        g_ev.push_back({7, rel(owner_38), 0});
        g_ev.back().back() = replay();
        return ptr<const uint8_t>(g_ev.back().back());
    }
    void handle_release(const uint8_t* h) override { g_ev.push_back({8, rel(h)}); }
    void box_list_reset(RmShadowBoxList* list) override { g_ev.push_back({9, rel(list)}); }
    const uint8_t* stage_parent(const uint8_t* node) override {
        g_ev.push_back({10, rel(node + 0x10), 0});
        g_ev.back().back() = replay();
        return ptr<const uint8_t>(g_ev.back().back());
    }
    const void* banc_get(BancGetter k, const uint8_t* obj) override {
        const uint64_t a = reinterpret_cast<uintptr_t>(obj);
        g_ev.push_back({11, (uint32_t)k, (uint32_t)a, (uint32_t)(a >> 32), 0});
        g_ev.back().back() = replay();
        return ptr<const void>(g_ev.back().back());
    }
    RmShadowBox* box_alloc(RmShadowBoxList* list) override {
        g_ev.push_back({12, rel(reinterpret_cast<uint8_t*>(list) + 0x88), 0});
        g_ev.back().back() = replay();
        return ptr<RmShadowBox>(g_ev.back().back());
    }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(R, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != R) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    std::vector<uint8_t> after(SIZE);
    uint32_t bad = 0, shown = 0;
    Hooks hooks;
    RenderingModeGlobals g;
    g.graphics = R + GFXF - 0x2e5;
    g.root = reinterpret_cast<const RmRoot*>(R + ROOTF - 0x58);
    g.gsys = reinterpret_cast<RmGsys*>(R + GSYSF - 0xeea0);
    g.stage_owner = R + OWNER;
    for (uint32_t c = 0; c < n; c++) {
        rd(R, SIZE);
        g_want.resize(rd32());
        for (auto& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(after.data(), SIZE);
        g_ev.clear();
        scene_rendering_mode_apply(reinterpret_cast<RmScene*>(R + S), g, hooks);
        const bool eb = g_ev != g_want, mb = std::memcmp(R, after.data(), SIZE) != 0;
        if (eb || mb) {
            bad++;
            if (shown++ < 6) {
                std::printf("case %u (mode %u):%s\n", c, R[GFXF], eb ? " events" : "");
                for (size_t i = 0; eb && i < g_ev.size() + g_want.size(); i++) {
                    const auto* e = i < g_ev.size() ? &g_ev[i] : &g_want[i - g_ev.size()];
                    std::printf("  %s:", i < g_ev.size() ? "port" : "engine");
                    for (uint32_t x : *e) std::printf(" %x", x);
                    std::printf("\n");
                }
                for (uintptr_t i = 0; i < SIZE; i += 4)
                    if (std::memcmp(R + i, &after[i], 4)) {
                        uint32_t p, e;
                        std::memcpy(&p, R + i, 4), std::memcpy(&e, &after[i], 4);
                        std::printf("  +%05lx port %08x engine %08x\n", (unsigned long)i, p, e);
                    }
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
