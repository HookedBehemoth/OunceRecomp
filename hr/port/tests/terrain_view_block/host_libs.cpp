// Runs tera::Scene::ViewRefresh (libs/src/tera/tera_ViewBlock.cpp) on emu.py's cases, in place at the emulator's
// address. The calls are compared with the log, the region after it as words; the floats of the block may be off by
// 1e-6 of their size.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_view_block [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "tera/tera_GroundDraw.h"
#include "tera/tera_Height.h"
#include "tera/tera_System.h"

namespace {
constexpr uint64_t kD = 0x10000000, kRSize = 0x12000;
struct Entry { uint32_t id; uint64_t a[4], r; };
std::vector<Entry> g_log;
size_t g_at;
bool g_bad;
uint64_t hook(uint32_t id, uint64_t a, uint64_t b = 0, uint64_t c = 0, uint64_t d = 0) {
    if (g_at >= g_log.size()) { g_bad = true; return 0; }
    const Entry& e = g_log[g_at++];
    if (e.id != id || e.a[0] != a || e.a[1] != b || e.a[2] != c || e.a[3] != d) g_bad = true;
    return e.r;
}
uint64_t at(const void* p) { return reinterpret_cast<uint64_t>(p); }
struct Writer : tera::ViewBlockWriter {
    void Write(const tera::Scene& s, u32 copy, agl::UniformBlock& b) override { hook(4, at(this), at(&s), copy, at(&b)); }
};
}  // namespace
void agl::detail::FlushMappedRange(MemoryPool* p, s64 offset, s64 size) { hook(2, at(p), offset, size); }
tera::DrawerUnit* tera::DrawerUnit::CastFrom(SceneView* v) { return reinterpret_cast<DrawerUnit*>(hook(3, at(v))); }

int main(int, char** argv) {
    auto map = [](uint64_t a, size_t n) {
        return mmap(reinterpret_cast<void*>(a), n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == reinterpret_cast<void*>(a);
    };
    if (!map(kD, kRSize) || !map(0x84eb0000, 0x1000)) return 2;
    tera::Descriptor::SetDefault(reinterpret_cast<tera::Descriptor*>(0x84eb0920));
    tera::System::s_pInstance = reinterpret_cast<tera::System*>(kD + 0x4000);
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    std::vector<uint8_t> before(kRSize), after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t view, all, nl;
        rd(&view, 4), rd(&all, 4), rd(before.data(), kRSize), rd(after.data(), kRSize), rd(&nl, 4);
        g_log.resize(nl);
        for (Entry& e : g_log) rd(&e.id, 4), rd(e.a, 32), rd(&e.r, 8);
        g_at = 0, g_bad = false;
        auto* mem = reinterpret_cast<uint8_t*>(kD);
        std::memcpy(mem, before.data(), kRSize);
        Writer writer;
        agl::UniformBlock block;
        for (int j = 0; j < 3; j++) std::memcpy(mem + 0x5000 + 0xf8 * j + 0x38, &block, 8);
        std::memcpy(mem + 0x8e00, &writer, 8);
        reinterpret_cast<tera::Scene*>(kD)->ViewRefresh(view, all != 0);
        for (int j = 0; j < 3; j++) std::memcpy(mem + 0x5000 + 0xf8 * j + 0x38, before.data() + 0x5000 + 0xf8 * j + 0x38, 8);
        std::memcpy(mem + 0x8e00, before.data() + 0x8e00, 8);
        bool ok = !g_bad && g_at == nl;
        if (!ok && bad < 10) std::printf("case %u: calls %zu of %u%s\n", i, g_at, nl, g_bad ? ", differ" : "");
        for (uint32_t o = 0; o < kRSize; o += 4) {
            float p, q;
            std::memcpy(&p, mem + o, 4), std::memcpy(&q, after.data() + o, 4);
            if (std::memcmp(&p, &q, 4) == 0 || (o >= 0x9000 && std::fabs(p - q) <= 1e-6f * std::fabs(q))) continue;
            if (ok && bad < 10) std::printf("case %u (all %u): region +%#x: libs %g engine %g\n", i, all, o, p, q);
            ok = false;
        }
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
