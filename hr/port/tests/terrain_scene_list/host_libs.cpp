// Tests tera::SceneList::Add (libs/src/tera/tera_SceneList.cpp) against the last part of the scene load f_80b0c4e0,
// 0x80b0cb80 .. 0x80b0cd10: every call and the region after, in place at the emulator's address.
// Stubs that log: the locks, the callbacks, f_809dc340. The engine's list of listeners is a global; the test has a copy.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_scene_list [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_SceneList.h"
#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x3000;
struct Entry { uint32_t id; uint64_t a[4]; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
void hook(uint32_t id, uint64_t a, uint64_t b = 0, uint64_t c = 0, uint64_t d = 0) {
    if (g_bad || g_at >= g_log.size()) { g_bad = true; return; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a[0] != a || e.a[1] != b || e.a[2] != c || e.a[3] != d) {
        g_bad = true;
        std::printf("  call %zu: %u %llx %llx, engine %u %llx %llx\n", g_at, id, (unsigned long long)a, (unsigned long long)b, e.id, (unsigned long long)e.a[0], (unsigned long long)e.a[1]);
    }
}
uint32_t g_set;
struct Callback : tera::SceneAddedCallback {
    void OnSceneAdded(tera::Scene& s) override { hook(4, at(this), at(&s)); }
    bool IsSet() override { hook(3, at(this)); return g_set & 1; }
};
}  // namespace
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, at(p)); }
void UnlockMutex(MutexType* p) { hook(2, at(p)); }
}  // namespace nn::os
namespace tera {
System* System::s_pInstance;
void SceneList::Show(void* shown, SceneStage* stage, Scene& scene, u8 how) { hook(5, at(shown), at(stage), at(&scene), how); }
}  // namespace tera

int main(int, char** argv) {
    auto* mem = static_cast<uint8_t*>(mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    if (mem != reinterpret_cast<uint8_t*>(kD)) return 2;
    static Callback callback;
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(mem + 0xb00);
    tera::SceneAddedListeners::s_pInstance = reinterpret_cast<tera::SceneAddedListeners*>(mem + 0x1800);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    constexpr uint32_t kObjects[] = {0xa38, 0x1908, 0x1948, 0x1988};
    for (uint32_t i = 0; i < n; i++) {
        uint32_t nl;
        rd(mem, kRSize), rd(&nl, 4);
        g_log.resize(nl);
        g_set = 0;
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 32);
        // (the engine's answer shows in what it calls next)
        for (size_t k = 0; k + 1 < nl; k++) if (g_log[k].id == 3 && g_log[k + 1].id == 4) g_set = 1;
        rd(after.data(), kRSize);
        uint64_t saved[4];
        for (int k = 0; k < 4; k++) std::memcpy(&saved[k], mem + kObjects[k], 8), std::memcpy(mem + kObjects[k], &callback, 8);
        g_at = 0, g_bad = false;
        reinterpret_cast<tera::SceneList*>(mem)->Add(*reinterpret_cast<tera::Scene*>(mem + 0x880), *reinterpret_cast<tera::SceneLoadArg*>(mem + 0xa00));
        for (int k = 0; k < 4; k++) std::memcpy(mem + kObjects[k], &saved[k], 8);
        bool ok = !g_bad && g_at == nl;
        if (!ok && bad < 8) std::printf("case %u: calls %zu of %u\n", i, g_at, nl);
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 8) std::printf("case %u: region +%#x: libs %02x engine %02x\n", i, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
