// Runs tera::Scene::Unload and SortNodeResources (libs/src/tera/tera_SceneUnload.cpp, with tera_NodeIds.cpp's
// UpdateNodeTable) on emu.py's cases, in place at the emulator's address: every call, and the region after.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_scene_unload [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

#include "nn/os/os_Tick.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0xc000;
struct Entry { uint32_t id; uint64_t a[4]; std::vector<std::pair<uint32_t, uint32_t>> writes; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad, g_on;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
void hook(uint32_t id, uint64_t a = 0, uint64_t b = 0, uint64_t c = 0, uint64_t d = 0) {
    if (g_bad) return;
    if (g_at >= g_log.size()) { g_bad = true; std::printf("  call %u past the engine's\n", id); return; }
    const Entry& e = g_log[g_at++];
    const uint64_t got[4] = {a, b, c, d};
    if (e.id != id || std::memcmp(got, e.a, 32) != 0) {
        g_bad = true;
        std::printf("  call %zu: %u %llx %llx, engine %u %llx %llx\n", g_at, id, (unsigned long long)a, (unsigned long long)b, e.id, (unsigned long long)e.a[0], (unsigned long long)e.a[1]);
    }
    for (auto [o, v] : e.writes) std::memcpy(reinterpret_cast<void*>(kD + o), &v, 4);
}
bool inRegion(void* p) { return at(p) >= kD && at(p) < kD + kRSize; }
}  // namespace
void operator delete(void* p) noexcept { if (inRegion(p)) hook(8, at(p)); else std::free(p); }
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }
void* operator new(std::size_t n) { return std::malloc(n ? n : 1); }
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, at(p)); }
void UnlockMutex(MutexType* p) { hook(2, at(p)); }
void AcquireWriteLock(ReaderWriterLockType* p) { hook(12, at(p)); }
void ReleaseWriteLock(ReaderWriterLockType* p) { hook(13, at(p)); }
s64 GetSystemTickFrequency() { return 10000; }
s64 ConvertToTimeSpan(Tick t) { return t; }
void SleepThread(s64 t) {
    hook(t == 10 ? 7 : 99);
    if (!g_bad) return;
    // (after a wrong call nothing else frees the resources: the wait must end)
    for (uint64_t r = kD + 0x4018; r < kD + 0x4c00; r += 0x20) std::memset(reinterpret_cast<void*>(r), 0, 4);
}
}  // namespace nn::os
namespace tera {
System* System::s_pInstance;
void Mutex::Lock() { hook(1, at(this)); }
void Mutex::Unlock() { hook(2, at(this)); }
void Residency::ReleaseAll(Scene& s) { hook(3, at(this), at(&s)); }
bool Scene::RequestLevels(u32 l, bool r) { hook(4, at(this), l, r); return false; }
void Scene::StreamRefresh(bool a, bool b) { hook(5, at(this), a, b); }
void StageHeader::Reset() { hook(9, at(this)); }
void Scene::ViewRefresh(u32, bool) {}
bool StreamManager::ReleaseTexture(Scene& s, Node& n, const u8& id, bool notify) { hook(6, at(&s), at(&n), id, notify); return false; }
}  // namespace tera

int main(int, char** argv) {
    auto* mem = static_cast<uint8_t*>(mmap(reinterpret_cast<void*>(kD), kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0));
    if (mem != reinterpret_cast<uint8_t*>(kD)) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, nl, nw;
        rd(mem, kRSize), rd(&kind, 4), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) {
            rd(&e.id, 4), rd(e.a, 32), rd(&nw, 4);
            e.writes.resize(nw);
            for (auto& [o, v] : e.writes) rd(&o, 4), rd(&v, 4);
        }
        rd(after.data(), kRSize);
        auto& scene = *reinterpret_cast<tera::Scene*>(mem);
        tera::System::s_pInstance = mem[0xbff8] ? reinterpret_cast<tera::System*>(mem + 0x7500) : nullptr;
        g_at = 0, g_bad = false;
        if (kind == 0) scene.Unload();
        else tera::Scene::SortNodeResources(reinterpret_cast<tera::Node*>(mem + 0x3500), scene.descriptors);
        bool ok = !g_bad && g_at == nl;
        if (!ok && bad < 8) std::printf("case %u kind %u: calls %zu of %u\n", i, kind, g_at, nl);
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (bad < 8) std::printf("case %u kind %u: region +%#x: libs %02x engine %02x\n", i, kind, o, mem[o], after[o]);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
