// Runs tera::GameSceneSetup::Apply (libs/src/tera/tera_SceneSetup.cpp) on emu.py's cases, in place at the emulator's
// address; the calls are compared with the log and the region after it bitwise.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_scene_setup [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_SceneSetup.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x9000;
struct Entry { uint32_t id; uint64_t a[2], r; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t g_names[2];
uint32_t g_flag, g_mode;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, uint64_t a, uint64_t b = 0) {
    if (g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a[0] != a || e.a[1] != b) g_bad = true;
    return e.r;
}
}  // namespace
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, at(p)); }
void UnlockMutex(MutexType* p) { hook(2, at(p)); }
}  // namespace nn::os
namespace tera {
void Descriptor::UpdateTextureSize() { hook(4, at(this)); }
GroundStage* GroundStage::CastFrom(void* s) { return reinterpret_cast<GroundStage*>(hook(5, at(s))); }
NormalMapType* NormalMapType::CastFrom(ResourceType* t) { return reinterpret_cast<NormalMapType*>(hook(6, at(t))); }
void Scene::ResetViews(bool locked) { hook(7, at(this), locked); }
void SceneViewSetup(Scene* s, u32 mode) { hook(8, at(s), mode); }
u32 GetViewSetupMode() { return g_mode; }
bool TerrainComponent::FindVariants() {
    std::memcpy(&colour_variant, g_names, 16);
    return g_flag;
}
}  // namespace tera

int main(int, char** argv) {
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    if (mmap(mem, kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t nl;
        rd(g_names, 16), rd(&g_flag, 4), rd(&g_mode, 4), rd(mem, kRSize), rd(after.data(), kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 16), rd(&e.r, 8);
        g_at = 0, g_bad = false;
        reinterpret_cast<tera::GameSceneSetup*>(kD + 0x3500)->Apply(*reinterpret_cast<tera::Scene*>(kD));
        bool ok = !g_bad && g_at == nl;
        if (!ok && bad < 10) std::printf("case %u: calls %zu of %u%s\n", i, g_at, nl, g_bad ? ", differ" : "");
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 10) std::printf("case %u: region +%#x: libs %02x engine %02x\n", i, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
