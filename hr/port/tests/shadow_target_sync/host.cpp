// Compares hr/port/shadow/shadow_target_sync.cpp with the engine's f_807319e0 from emu.py: the hook calls in order
// (arguments bitwise) and the whole data region after the call (T, G, S, M, the slots and the free lists; the port's
// model fields written back at the engine's offsets). The region is mapped at the engine's addresses. No masks.
// Build and run: hr/port/tests/run.sh shadow_target_sync [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/shadow/shadow_target_sync.h"

using namespace hr::port::shadow;

namespace {
constexpr uintptr_t T = 0x10000000, G = 0x10001000, M = 0x10002000, SIZE = 0x5000;
uint8_t* const R = reinterpret_cast<uint8_t*>(T);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
template <class V> V at(uintptr_t a) { V v; std::memcpy(&v, reinterpret_cast<void*>(a), sizeof v); return v; }
template <class V> void put(uintptr_t a, V v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }
std::vector<std::vector<uint32_t>> g_ev, g_want;
TexManager* g_m;
const ShadowTargetDescs* g_t;
}  // namespace

namespace hr::port::shadow {
void target_view_refresh(void* view, const void* dv) {
    g_ev.push_back({4, (uint32_t)(static_cast<const uint8_t*>(view) - g_t->view_1e8 + 0x1e8), (uint32_t)reinterpret_cast<uintptr_t>(dv)});
}
void tex_manager_lock(TexManager* m) { g_ev.push_back({m == g_m ? 1u : 0xdeadu}); }
void tex_manager_unlock(TexManager* m) { g_ev.push_back({m == g_m ? 2u : 0xdeadu}); }
int32_t tex_register_view(TexManager* m, const uint8_t desc[0x20], const void* x2) {
    const size_t i = g_ev.size();
    const uint32_t id = i < g_want.size() && g_want[i].size() > 1 ? g_want[i][1] : 0;
    std::vector<uint32_t> e{m == g_m ? 3u : 0xdeadu, id, (uint32_t)(static_cast<const uint8_t*>(x2) - g_t->view_254 + 0x254), 0, 0};
    uint32_t w[8];
    std::memcpy(w, desc, 32);
    e.insert(e.end(), w, w + 8);
    g_ev.push_back(e);
    return (int32_t)id;
}
}  // namespace hr::port::shadow

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(R, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != R) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    std::vector<uint8_t> after(SIZE);
    uint32_t bad = 0, shown = 0;
    for (uint32_t c = 0; c < n; c++) {
        const int32_t w1 = (int32_t)rd32();
        rd(R, SIZE);
        g_want.resize(rd32());
        for (auto& e : g_want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        rd(after.data(), SIZE);
        ShadowTargetDescs t;
        t.unk_d0 = at<uint8_t>(T + 0xd0);
        std::memcpy(t.view_1e8, R + 0x1e8, 0x68);
        t.view_id = at<int32_t>(T + 0x250);
        std::memcpy(t.view_254, R + 0x254, 0x4c);
        t.unk_2a0 = at<uint16_t>(T + 0x2a0), t.unk_2a2 = at<uint8_t>(T + 0x2a2), t.dirty = at<uint32_t>(T + 0x2d4);
        TargetGraphicsGlobals g;
        g.default_view = reinterpret_cast<const void*>(at<uint64_t>(G + 0xd8));
        g.source = reinterpret_cast<const TargetDescSource*>(at<uint64_t>(G + 0xe8));
        TexManager m;
        m.slot_count = at<uint32_t>(M + 0x9f0), m.slots = reinterpret_cast<TexSlot*>(at<uint64_t>(M + 0x9f8));
        std::memcpy(m.lists, reinterpret_cast<void*>(M + 0xa00), 0x20);
        m.list_select = at<uint8_t>(M + 0xa60), m.id_base = at<uint16_t>(M + 0xa62), m.live = at<int32_t>(M + 0xa68);
        g_m = &m, g_t = &t;
        g_ev.clear();
        shadow_target_sync(t, w1, g, m);
        put(T + 0xd0, t.unk_d0);
        std::memcpy(R + 0x1e8, t.view_1e8, 0x68);
        put(T + 0x250, t.view_id);
        std::memcpy(R + 0x254, t.view_254, 0x4c);
        put(T + 0x2a0, t.unk_2a0), put(T + 0x2a2, t.unk_2a2), put(T + 0x2d4, t.dirty);
        std::memcpy(reinterpret_cast<void*>(M + 0xa00), m.lists, 0x20);
        put(M + 0xa68, m.live);
        const bool eb = g_ev != g_want, mb = std::memcmp(R, after.data(), SIZE) != 0;
        if (eb || mb) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u (w1 %d):%s\n", c, w1, eb ? " events" : "");
                for (size_t i = 0; eb && i < g_ev.size() + g_want.size(); i++) {
                    const auto* e = i < g_ev.size() ? &g_ev[i] : &g_want[i - g_ev.size()];
                    std::printf("  %s:", i < g_ev.size() ? "port" : "engine");
                    for (uint32_t x : *e) std::printf(" %x", x);
                    std::printf("\n");
                }
                for (uintptr_t i = 0; i < SIZE; i += 4)
                    if (std::memcmp(R + i, &after[i], 4))
                        std::printf("  +%05lx port %08x engine %08x\n", (unsigned long)i, at<uint32_t>(T + i),
                                    *reinterpret_cast<uint32_t*>(&after[i]));
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
