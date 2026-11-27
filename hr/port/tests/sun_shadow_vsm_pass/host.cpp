// Runs hr/port/shadow/sun_shadow_vsm_pass.cpp's sun_shadow_vsm_pass on the cases emu.py wrote and compares its hook
// calls, expanded into the engine's calls the way an adapter would make them (set_target: the view's apply, which
// clears its dirty word, then f_809ebaf0 with the framebuffer and viewport words; draw_fullscreen: DrawElements when
// the quad's count is nonzero; sync_program: the word swapped to 0), with the engine's call log, bitwise; then T's
// written words (+0x1d8, +0x750, +0x2e0).
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/sun_shadow_vsm_pass/host.cpp
//        hr/port/shadow/sun_shadow_vsm_pass.cpp -o <scratch>/vsm
// Run: <scratch>/vsm <cases.bin>
#include <bit>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/sun_shadow_vsm_pass.h"

using namespace hr::port::shadow;

namespace {

constexpr uint32_t ev(char c, int n = 0) { return (uint32_t)c | (uint32_t)n << 8; }
using Entry = std::vector<uint64_t>;
std::vector<Entry> g_log;
void log(Entry e) { g_log.push_back(std::move(e)); }
uint64_t f2u(float f) { return std::bit_cast<uint32_t>(f); }
uint64_t s64(int32_t v) { return (uint64_t)(int64_t)v; }

ShadowDepthArray g_depth;
int g_vsm_obj, g_temp_obj;
VsmProgram g_prog[7];
VsmUniformSlot g_slots[7][4];
int32_t g_needed;
uint32_t g_quad;
void* g_temp;

uint64_t tag(const void* p) {
    if (p == &g_depth) return 1;
    if (p == &g_vsm_obj) return 2;
    if (p == &g_temp_obj) return 3;
    return 0;
}
uint64_t pid(const VsmProgram& p) { return (uint64_t)(&p - g_prog); }

void desc(Entry& e, const VsmTargetDesc& d) {
    const char* n = d.name;
    e.push_back(std::strcmp(n, "vsm") == 0 ? 1 : std::strcmp(n, "vsm_temp") == 0 ? 2 : 0);
    for (uint64_t v : {(uint64_t)d.format, (uint64_t)d.type, s64(d.width), s64(d.height), s64(d.depth),
                       (uint64_t)d.mips, d.ptr, (uint64_t)d.unk_28, (uint64_t)d.unk_2c, (uint64_t)d.flags})
        e.push_back(v);
}
void vpfb(Entry& e, const VsmViewport& vp, const VsmFramebuffer& fb, bool fb_first) {
    Entry a{f2u(vp.rect[0]), f2u(vp.rect[1]), f2u(vp.rect[2]), f2u(vp.rect[3]), vp.mode, f2u(vp.min_depth),
            f2u(vp.max_depth)};
    Entry b{f2u(fb.width), f2u(fb.height), f2u(fb.min_x), f2u(fb.min_y), f2u(fb.max_x), f2u(fb.max_y)};
    for (uint64_t v : fb_first ? b : a) e.push_back(v);
    for (uint64_t v : fb_first ? a : b) e.push_back(v);
}

struct Hooks final : VsmPassHooks {
    int32_t layer_count(const ShadowDepthArray* d) override { if (d != &g_depth) std::abort(); log({ev('L')}); return g_needed; }
    void ensure_target(ShadowTarget& t, uint8_t keep, const VsmTargetDesc& d) override {
        Entry e{ev('E'), keep};
        desc(e, d);
        log(e);
        t.vsm_target = &g_vsm_obj;
    }
    void make_view(ShadowTarget& t) override { log({ev('V'), tag(t.vsm_target)}); }
    void* alloc_temp(const VsmTargetDesc& d, uint32_t w3) override {
        Entry e{ev('A'), w3};
        desc(e, d);
        log(e);
        return g_temp;
    }
    void set_draw_state() override { log({ev('S')}); }
    void set_viewport(const VsmViewport& vp, const VsmFramebuffer& fb) override {
        Entry e{ev('P')};
        vpfb(e, vp, fb, false);
        log(e);
    }
    void bind_quad_geometry() override { log({ev('G', 1)}); log({ev('G', 2)}); }
    void bind_program(VsmProgram& p) override { log({ev('B'), pid(p)}); }
    void sync_program(VsmProgram& p) override { log({ev('Y'), pid(p)}); p.sync = 0; }
    void set_uniform(VsmProgram& p, uint32_t slot, uint32_t count, const float* v) override {
        Entry e{ev('U'), pid(p), slot, count};
        for (uint32_t i = 0; i < count; i++) e.push_back(f2u(v[i]));
        log(e);
    }
    void commit_program(VsmProgram& p) override { log({ev('C'), pid(p)}); }
    void bind_texture(VsmProgram& p, const void* src, const uint8_t view[3]) override {
        log({ev('T'), pid(p), tag(src), view[0], view[1], view[2]});
    }
    void set_target(VsmTargetView& v, const VsmViewport& vp, const VsmFramebuffer& fb) override {
        log({ev('R'), tag(v.texture), v.dirty, v.layer, v.slice});
        v.dirty = 0;
        Entry e{ev('F')};
        vpfb(e, vp, fb, true);
        log(e);
    }
    void draw_fullscreen() override { if (g_quad) log({ev('D'), 5, 2, g_quad, 0x1234567890}); }
    void end_target() override { log({ev('X')}); }
    void texture_barrier(const void* t, uint64_t bits) override { log({ev('Z'), tag(t), bits}); }
    void free_temp(void* t) override { log({ev('Q'), tag(t)}); }
    void finish(ShadowTarget&) override { log({ev('W')}); }
};

template <class T> T rd(FILE* f) { T v{}; if (std::fread(&v, sizeof v, 1, f) != 1) { std::puts("short read"); std::exit(2); } return v; }

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    const uint32_t n = rd<uint32_t>(f);
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t count = rd<uint32_t>(f);
        g_needed = rd<int32_t>(f);
        g_depth.depth = rd<uint16_t>(f);
        g_depth.type = rd<uint16_t>(f);
        ShadowTarget t;
        t.width = rd<int32_t>(f);
        t.height = rd<int32_t>(f);
        t.unk_110 = rd<uint8_t>(f);
        t.flags_750 = rd<uint8_t>(f);
        VsmPassInput in;
        in.viewport_mode = rd<uint32_t>(f);
        g_temp = rd<uint64_t>(f) ? &g_temp_obj : nullptr;
        g_quad = rd<uint32_t>(f);
        for (int p = 0; p < 7; p++) {
            g_prog[p].sync = rd<uint32_t>(f);
            g_prog[p].uniform_count = rd<uint32_t>(f);
            for (int s = 0; s < 4; s++) g_slots[p][s].location = rd<int32_t>(f);
            g_prog[p].slots = g_slots[p];
        }
        VsmProgramSet set{&g_prog[0], count, &g_prog[1]};
        in.programs = &set;
        t.depth_array = &g_depth;
        const uint64_t e_view = rd<uint64_t>(f);
        const uint8_t e_750 = rd<uint8_t>(f);
        const uint64_t e_vsm = rd<uint64_t>(f);
        std::vector<Entry> elog(rd<uint32_t>(f));
        for (Entry& e : elog) {
            e.resize(rd<uint32_t>(f));
            for (uint64_t& v : e) v = rd<uint64_t>(f);
        }
        g_log.clear();
        Hooks h;
        sun_shadow_vsm_pass(t, in, h);
        bool ok = g_log == elog && e_view == 0x2e8 && t.sampled_view == &t.vsm_view && e_750 == t.flags_750 &&
                  e_vsm == 0x101600 && t.vsm_target == &g_vsm_obj;
        if (!ok) {
            if (bad++ < 5) {
                std::printf("case %u differs (log %zu / %zu, 750 %02x / %02x)\n", c, g_log.size(), elog.size(), e_750,
                            t.flags_750);
                for (size_t i = 0; i < std::max(g_log.size(), elog.size()); i++) {
                    const bool same = i < g_log.size() && i < elog.size() && g_log[i] == elog[i];
                    if (same) continue;
                    std::printf("  %zu:", i);
                    if (i < elog.size()) for (uint64_t v : elog[i]) std::printf(" %llx", (unsigned long long)v);
                    std::printf("  |");
                    if (i < g_log.size()) for (uint64_t v : g_log[i]) std::printf(" %llx", (unsigned long long)v);
                    std::printf("\n");
                    break;
                }
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
