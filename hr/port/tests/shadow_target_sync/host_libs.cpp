// The libs/ variant of host.cpp: gsys::SunShadowTarget::SyncViews (libs/src/gsys/gsys_SunShadowTarget.cpp) with the
// engine's f_807319e0 from emu.py: the target, the view source and the texture view manager are the libs
// engine-layout types used in place (the region mapped at the engine's addresses); the engine functions it calls
// (the mutex, RegisterView, RefreshDepthView, the globals) are the host's, logged. The hook calls in order (arguments
// bitwise) and the whole data region after the call compared bitwise. No masks.
// Build and run: LIBS=1 hr/port/tests/run.sh shadow_target_sync [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"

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
uint32_t off(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p) - T); }
}  // namespace

void nn::os::LockMutex(MutexType* m) { g_ev.push_back({off(m) == M - T + 0x9d0 ? 1u : 0xdeadu}); }
void nn::os::UnlockMutex(MutexType* m) { g_ev.push_back({off(m) == M - T + 0x9d0 ? 2u : 0xdeadu}); }
namespace gsys {
s32 TextureViewManager::RegisterView(const ShadowViewDescriptor& descriptor, const void* pExtra, const void* pArg,
                                     const char* pName, u32 flags) {
    const size_t i = g_ev.size();
    const uint32_t id = i < g_want.size() && g_want[i].size() > 1 ? g_want[i][1] : 0;
    const bool ok = off(this) == M - T && std::strcmp(pName, "countup") == 0;
    std::vector<uint32_t> e{ok ? 3u : 0xdeadu, id, off(pExtra), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pArg)), flags};
    uint32_t w[8];
    std::memcpy(w, &descriptor, 32);
    e.insert(e.end(), w, w + 8);
    g_ev.push_back(e);
    return static_cast<s32>(id);
}
TextureViewManager& GetTextureViewManager() { return *reinterpret_cast<TextureViewManager*>(M); }
const ShadowViewSource& GetShadowViewSource() { return *reinterpret_cast<const ShadowViewSource*>(at<uint64_t>(G + 0xe8)); }
const ShadowViewSource& GetSampledViewSource() { std::abort(); }
const void* GetDefaultShadowView() { return reinterpret_cast<const void*>(at<uint64_t>(G + 0xd8)); }
void RefreshDepthView(ShadowDepthViewInfo* pView, const void* pDefault) {
    g_ev.push_back({4, off(pView), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pDefault))});
}
}  // namespace gsys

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
        g_ev.clear();
        reinterpret_cast<gsys::SunShadowTarget*>(T)->SyncViews(w1);
        const bool eb = g_ev != g_want, mb = std::memcmp(R, after.data(), SIZE) != 0;
        if (eb || mb) {
            bad++;
            if (shown++ < 8) {
                std::printf("case %u (w1 %d):%s\n", c, w1, eb ? " events" : "");
                for (size_t i = 0; eb && i < g_ev.size() + g_want.size(); i++) {
                    const auto* e = i < g_ev.size() ? &g_ev[i] : &g_want[i - g_ev.size()];
                    std::printf("  %s:", i < g_ev.size() ? "libs" : "engine");
                    for (uint32_t x : *e) std::printf(" %x", x);
                    std::printf("\n");
                }
                for (uintptr_t i = 0; i < SIZE; i += 4)
                    if (std::memcmp(R + i, &after[i], 4))
                        std::printf("  +%05lx libs %08x engine %08x\n", (unsigned long)i, at<uint32_t>(T + i),
                                    *reinterpret_cast<uint32_t*>(&after[i]));
            }
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
