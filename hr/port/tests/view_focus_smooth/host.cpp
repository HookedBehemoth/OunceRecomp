// Compares hr/port/shadow/view_focus_smooth.cpp with the engine's results from emu.py: the three focus views (every
// byte, bitwise), the powf calls (arguments bitwise; the engine's result returned) and the inverse calls (the
// matrix's source; the engine's matrix written). No masks.
// Build and run: hr/port/tests/run.sh view_focus_smooth [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/view_focus_smooth.h"

using namespace hr::port::shadow;

namespace {

struct Pow { uint32_t x, y, r; };
struct Inv { uint64_t src; uint32_t m[12]; };
std::vector<Pow> g_pow;
std::vector<Inv> g_inv;
size_t g_pow_i, g_inv_i;
bool g_hook_bad;
alignas(16) uint8_t g_d[0x28], g_views[0x78], g_owner[0x1f8], g_trans[0x38], g_att[0x40], g_default[0x38];

template <class T> T rd(FILE* f) { T v; if (std::fread(&v, sizeof v, 1, f) != 1) std::exit(2); return v; }
void rdn(FILE* f, void* p, size_t n) { if (std::fread(p, 1, n, f) != n) std::exit(2); }
uint32_t u(float x) { uint32_t v; std::memcpy(&v, &x, 4); return v; }

}  // namespace

namespace hr::port::shadow {
float focus_powf(float x, float y) {
    if (g_pow_i >= g_pow.size()) { g_hook_bad = true; return 0; }
    const Pow& p = g_pow[g_pow_i++];
    if (p.x != u(x) || p.y != u(y)) g_hook_bad = true;
    float r; std::memcpy(&r, &p.r, 4); return r;
}
void focus_mtx34_inverse(float out[3][4], const float in[3][4]) {
    if (g_inv_i >= g_inv.size()) { g_hook_bad = true; return; }
    const Inv& v = g_inv[g_inv_i++];
    const uint8_t* src = reinterpret_cast<const uint8_t*>(in);
    const uint64_t s = src == g_trans + 8 ? 0 : src == g_att + 0x10 ? 1 : src == g_default + 8 ? 2 : 0xff;
    if (s != v.src) g_hook_bad = true;
    std::memcpy(out, v.m, 48);
}
}  // namespace hr::port::shadow

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    const uint32_t n = rd<uint32_t>(f);
    rdn(f, g_default + 8, 48);
    uint32_t bad = 0, shown = 0;
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t view = rd<uint32_t>(f), step = rd<uint32_t>(f);
        const uint8_t owner = rd<uint8_t>(f), trans = rd<uint8_t>(f), att = rd<uint8_t>(f);
        rdn(f, g_d, sizeof g_d); rdn(f, g_views, sizeof g_views); rdn(f, g_owner, sizeof g_owner);
        rdn(f, g_trans, sizeof g_trans); rdn(f, g_att, sizeof g_att);
        g_pow.resize(rd<uint32_t>(f));
        for (auto& p : g_pow) { p.x = rd<uint32_t>(f); p.y = rd<uint32_t>(f); p.r = rd<uint32_t>(f); }
        g_inv.resize(rd<uint32_t>(f));
        for (auto& v : g_inv) { v.src = rd<uint64_t>(f); rdn(f, v.m, 48); }
        uint8_t want[0x78];
        rdn(f, want, sizeof want);
        // the guest pointers to host pointers
        void* p = g_views; std::memcpy(g_d + 0x10, &p, 8);
        p = trans ? static_cast<void*>(g_trans) : nullptr; std::memcpy(g_owner + 0x78, &p, 8);
        p = att ? static_cast<void*>(g_att) : nullptr; std::memcpy(g_owner + 0x1f0, &p, 8);
        g_pow_i = g_inv_i = 0;
        g_hook_bad = false;
        float s; std::memcpy(&s, &step, 4);
        view_focus_smooth(*reinterpret_cast<FocusSet*>(g_d), view,
                          owner ? reinterpret_cast<const FocusOwner*>(g_owner) : nullptr, s,
                          reinterpret_cast<const FocusMatrixObject*>(g_default));
        const bool hooks = g_hook_bad || g_pow_i != g_pow.size() || g_inv_i != g_inv.size();
        const bool views = std::memcmp(g_views, want, sizeof want) != 0;
        if ((hooks || views) && shown++ < 10) {
            std::printf("case %u: %s%s\n", c, hooks ? "hooks " : "", views ? "views" : "");
            for (int i = 0; i < 0x78; i += 4) {
                uint32_t a, b; std::memcpy(&a, g_views + i, 4); std::memcpy(&b, want + i, 4);
                if (a != b) std::printf("  +0x%02x port %08x engine %08x\n", i, a, b);
            }
        }
        bad += hooks || views;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
