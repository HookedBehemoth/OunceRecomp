// Runs tera::QueryGroundMaterial (libs/src/tera/tera_GroundMaterial.cpp) on emu.py's cases, in place at the emulator's
// address. Results, calls and the region after are compared bitwise; a case whose weights differ by 1 at most in all and
// whose other bytes are the same is counted apart (a rounding at a half).
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_ground_material [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x10000;
struct Entry { uint32_t id; uint64_t a[3]; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
}  // namespace
namespace tera {
void InvalidateMappedRange(agl::detail::MemoryPool* p, s64 o, s64 n) {
    if (g_at >= g_log.size()) { g_bad = true; return; }
    const Entry& e = g_log[g_at++];
    if (e.id != 4 || e.a[0] != reinterpret_cast<uint64_t>(p) || e.a[1] != (uint64_t)o || e.a[2] != (uint64_t)n) g_bad = true;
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
    uint32_t n, bad = 0, edge = 0, found = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        float pt[2];
        uint32_t lvl, null, res, nl;
        rd(pt, 8), rd(&lvl, 4), rd(&null, 4), rd(mem, kRSize), rd(&res, 4), rd(after.data(), kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 24);
        g_at = 0, g_bad = false;
        const uint64_t before = *reinterpret_cast<uint64_t*>(mem + 0xc800);
        const auto got = static_cast<uint32_t>(tera::QueryGroundMaterial(reinterpret_cast<tera::GroundMaterials*>(mem + 0xc800),
            *reinterpret_cast<nn::util::Float2*>(mem + 0xc810), null ? nullptr : reinterpret_cast<tera::Scene*>(kD), lvl));
        found += std::memcmp(&before, after.data() + 0xc800, 8) != 0;
        bool ok = !g_bad && g_at == nl && got == res, near = false;
        for (uint32_t o = 0; o < kRSize && ok; o++) {
            if (mem[o] == after[o]) continue;
            if (o >= 0xc804 && o < 0xc808 && std::abs(mem[o] - after[o]) <= 1) { near = true; continue; }
            if (bad < 10) std::printf("case %u: region +%#x: libs %02x engine %02x\n", i, o, mem[o], after[o]);
            ok = false;
        }
        if (got != res && bad < 10) std::printf("case %u: result %d engine %d\n", i, (int)got, (int)res);
        bad += !ok, edge += ok && near;
    }
    std::printf("%u cases (%u with materials), %u differ, %u at a half\n", n, found, bad, edge);
    return bad != 0;
}
