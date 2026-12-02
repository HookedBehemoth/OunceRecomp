// Runs tera::QueryGroundHeight (libs/src/tera/tera_GroundHeight.cpp) on emu.py's cases, in place at the emulator's
// address. Results, calls and the region after are compared; the height may be off by 0.04 + 1e-4 of itself.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_ground_height [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x10000;
struct Entry { uint32_t id; uint64_t a[3], r; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
uint64_t hook(uint32_t id, uint64_t a, uint64_t b = 0, uint64_t c = 0) {
    if (g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a[0] != a || e.a[1] != b || e.a[2] != c) g_bad = true;
    return e.r;
}
}  // namespace
namespace nn::os {
void LockMutex(MutexType* p) { hook(1, at(p)); }
void UnlockMutex(MutexType* p) { hook(2, at(p)); }
}  // namespace nn::os
namespace tera {
void InvalidateMappedRange(agl::detail::MemoryPool* p, s64 o, s64 n) { hook(4, at(p), o, n); }
GroundResult QueryGroundMaterial(GroundMaterials*, const nn::util::Float2& p, Scene* s, u32 level) {
    return static_cast<GroundResult>(static_cast<u32>(hook(3, at(&p), at(s), level)));
}
}  // namespace tera

int main(int, char** argv) {
    auto map = [](uint64_t a, size_t n) {
        return mmap(reinterpret_cast<void*>(a), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == reinterpret_cast<void*>(a);
    };
    if (!map(kD, kRSize) || !map(0x84eb0000, 0x1000)) return 2;
    auto* def = reinterpret_cast<tera::Descriptor*>(0x84eb0920);
    def->id = 7, def->slot = 0x1f;
    tera::Descriptor::SetDefault(def);
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(kD + 0x3000);
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, found = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        float pt[2];
        uint32_t lvl, il, mat, dfm, null, res, nl;
        rd(pt, 8), rd(&lvl, 4), rd(&il, 4), rd(&mat, 4), rd(&dfm, 4), rd(&null, 4), rd(mem, kRSize), rd(&res, 4), rd(after.data(), kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 24), rd(&e.r, 8);
        g_at = 0, g_bad = false;
        auto* h = reinterpret_cast<float*>(mem + 0xc800);
        const auto got = static_cast<uint32_t>(tera::QueryGroundHeight(h, *reinterpret_cast<nn::util::Float2*>(mem + 0xc810),
            null ? nullptr : reinterpret_cast<tera::Scene*>(kD), lvl, il, mat, dfm));
        bool ok = !g_bad && g_at == nl && got == res;
        if (!ok && bad < 10) std::printf("case %u: result %d engine %d, calls %zu of %u%s\n", i, (int)got, (int)res, g_at, nl, g_bad ? ", differ" : "");
        float eh;
        std::memcpy(&eh, after.data() + 0xc800, 4);
        found += eh != 123.5f;
        if (std::fabs(eh - *h) <= 0.04f + 1e-4f * std::fabs(eh)) *h = eh;
        for (uint32_t o = 0; o < kRSize && ok; o += 4) {
            if (std::memcmp(mem + o, after.data() + o, 4) == 0) continue;
            float p, q;
            std::memcpy(&p, mem + o, 4), std::memcpy(&q, after.data() + o, 4);
            if (bad < 10) std::printf("case %u: region +%#x: libs %g engine %g\n", i, o, p, q);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases (%u with a height), %u differ\n", n, found, bad);
    return bad != 0;
}
