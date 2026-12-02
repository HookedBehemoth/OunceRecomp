// Tests the two parts of the scene load 0x80a34fa0 that set up the ground materials, in libs/src/tera/tera_SceneMaterials.cpp:
//   kind 0: SetUpMaterialTextures, 0x80a35a9c .. 0x80a35c7c (the engine reads the materials' values in the same loop, so
//           scene +0x1e68 is not compared);
//   kind 1: Scene::FinishLoad, 0x80a35828 .. 0x80a35944, and StreamManager::ResetLayoutMisses f_83ac67a0.
// Compared: every call and the region after. Stubs that log: the lock, the run-time cast of the view, its virtuals +0x58
// and +0x70, the node ids 0x80a33720, the views' size 0x80a3a2d0.
// Not produced: the editor without a first view (the engine reads a null pointer).
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_scene_materials [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_GroundDraw.h"
#include "tera/tera_Height.h"
#include "tera/tera_SceneFile.h"
#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0xa000;
struct Entry { uint32_t id; uint64_t a[3], r; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    if (g_bad || g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a[0] != a || e.a[1] != b || e.a[2] != c) {
        g_bad = true;
        std::printf("  call %zu: %u %llx %llx, engine %u %llx %llx\n", g_at, id, (unsigned long long)a, (unsigned long long)b, e.id, (unsigned long long)e.a[0], (unsigned long long)e.a[1]);
    }
    return e.r;
}
}  // namespace
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, at(p)); }
void UnlockMutex(MutexType* p) { hook(2, at(p)); }
}  // namespace nn::os
namespace tera {
System* System::s_pInstance;
DrawerUnit* DrawerUnit::CastFrom(SceneView* v) { return reinterpret_cast<DrawerUnit*>(hook(3, at(v))); }
void SceneView::SetMaterialCount(u32 n) { hook(4, at(this), n); }
const MaterialTextureRef* SceneView::GetMaterialTexture(u32 i) { return reinterpret_cast<const MaterialTextureRef*>(hook(5, at(this), i)); }
void SceneNodeIds(Scene* s) { hook(6, at(s)); }
void ViewSetSize(DrawView* v, const Scene* s, f32 size) {
    uint32_t bits;
    std::memcpy(&bits, &size, 4);
    hook(7, at(v), at(s), bits);
}
}  // namespace tera

int main(int, char** argv) {
    auto* mem = static_cast<uint8_t*>(mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    if (mem != reinterpret_cast<uint8_t*>(kD)) return 2;
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(mem + 0x7800);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, nl;
        rd(mem, kRSize), rd(&kind, 4), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 24), rd(&e.r, 8);
        rd(after.data(), kRSize);
        auto& scene = *reinterpret_cast<tera::Scene*>(mem);
        g_at = 0, g_bad = false;
        if (kind == 1) scene.FinishLoad();
        else if (scene.view_slots != nullptr) tera::SetUpMaterialTextures(scene, *reinterpret_cast<tera::SceneFile*>(mem + 0x4a00));
        bool ok = !g_bad && g_at == nl;
        if (!ok && bad < 8) std::printf("case %u kind %u: calls %zu of %u\n", i, kind, g_at, nl);
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o] || (kind == 0 && o >= 0x1e68 && o < 0x2c68)) continue;
            if (bad < 8) std::printf("case %u kind %u: region +%#x: libs %02x engine %02x\n", i, kind, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
