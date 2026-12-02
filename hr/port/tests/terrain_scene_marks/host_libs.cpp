// Tests tera::Scene::SetUpFolders (libs/src/tera/tera_SceneFolders.cpp) against the part 0x80a35704 .. 0x80a35828 of the
// scene load f_80a34fa0, and Scene::MarkSecondFolder of one node against f_83a79610 in both of its modes: every call with
// its path, and the region after, in place at the emulator's address.
// Stubs: the heap, the search for a file f_8348b090, the making of folders f_83acc560, the text formatting (here snprintf).
// Not tested: more than 0x8000 nodes waiting at once.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_scene_marks [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "sead/sead_Delegate1.h"
#include "tera/tera_Node.h"
#include "tera/tera_Path.h"
#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kQueue = 0x40000000, kRSize = 0x8000;
struct Entry { uint32_t id; uint64_t arg, result; std::string text; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t hook(uint32_t id, uint64_t arg, const char* text = "") {
    if (g_bad || g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.arg != arg || e.text != text) {
        g_bad = true;
        std::printf("  call %zu: %u %llx %s, engine %u %llx %s\n", g_at, id, (unsigned long long)arg, text, e.id, (unsigned long long)e.arg, e.text.c_str());
    }
    return e.result;
}
}  // namespace
void* operator new[](std::size_t size, sead::Heap* heap, s32 align, const std::nothrow_t&) noexcept {
    if (size != 0x40000 || align != -8) g_bad = true;
    return reinterpret_cast<void*>(hook(1, reinterpret_cast<uint64_t>(heap)));
}
void operator delete[](void* p) noexcept {
    if (p == reinterpret_cast<void*>(kQueue)) hook(2, kQueue);
    else std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept { operator delete[](p); }
namespace tera {
System* System::s_pInstance;
void System::FindFile(void* device, bool* exists, const char* path) { *exists = hook(3, reinterpret_cast<uint64_t>(device), path) != 0; }
bool PrepareFolder(const char* path) { return hook(4, 0, path) != 0; }
}  // namespace tera

int main(int, char** argv) {
    auto map = [](uint64_t a, size_t n) { return mmap(reinterpret_cast<void*>(a), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == reinterpret_cast<void*>(a); };
    if (!map(kD, kRSize) || !map(kQueue, 0x40000)) return 2;
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(mem + 0x3800);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind, arg, prepared, nl;
        rd(&kind, 4), rd(&arg, 4), rd(&prepared, 4), rd(mem, kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) {
            uint32_t size;
            rd(&e.id, 4), rd(&e.arg, 8), rd(&e.result, 8), rd(&size, 4);
            e.text.resize(size);
            rd(e.text.data(), size);
        }
        rd(after.data(), kRSize);
        g_at = 0, g_bad = false;
        auto& scene = *reinterpret_cast<tera::Scene*>(mem);
        if (kind == 0) scene.SetUpFolders(reinterpret_cast<sead::Heap*>(0xabcdef0), arg & 1);
        else scene.MarkSecondFolder(*scene.root, arg & 1);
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
