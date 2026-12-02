// The libs/ variant of host.cpp: compares gsys::CullVfxEmitterSet (libs/src/gsys/gsys_VfxCallback.cpp, with
// gsys::TestOccluderSphere from gsys_Occluder.cpp) with the engine's vfx_gsys_eset_cull 0x82bf1020 from emu.py: the
// result, and that the region is left unchanged. The region is mapped at the engine's addresses and used in place: the
// emitter set, the info, the camera block and V's occluder (V+0x608 as gsys::GridOccluder, the engine's layout).
// The occluder's projection modes 1 / 2: emu.py's stubs of the engine's rectangle functions log their arguments as
// events and write a random rectangle; gsys::CalcOccluderRectMode1 / 2 (gsys_OccluderRect.cpp, not linked here) are defined here
// to take the next event, check its mode, projection and arguments (floats within libs_compare's tolerance) and write
// its rectangle.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_gsys_cull [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_VfxCallback.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x8000;
constexpr uintptr_t ESET = 0x0000, EI = 0x400, O = 0x4000, DEFF = 0x5f00, GSYSF = 0x5f80;
uint8_t* const R = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }

// the case's rectangle events (mode, centre words, [radius words], rectangle) and the next one
std::vector<std::vector<uint32_t>> g_events;
size_t g_next;
bool g_eventsBad;
const gsys::GridProjSetup* g_proj;
uint32_t fword(f32 x) { uint32_t u; std::memcpy(&u, &x, 4); return u; }
void TakeRect(uint32_t mode, const gsys::GridProjSetup& proj, gsys::OccluderRect& rect, const f32* v, const f32* r) {
    if (g_next >= g_events.size()) { g_eventsBad = true; return; }
    const std::vector<uint32_t>& e = g_events[g_next++];
    const size_t nargs = mode == 1 ? 3 : 6;
    if (e.size() != 1 + nargs + 4 || e[0] != mode || &proj != g_proj) { g_eventsBad = true; return; }
    for (size_t i = 0; i < nargs; i++) {
        const uint32_t got = fword(i < 3 ? v[i] : r[i - 3]);
        if (got != e[1 + i] && !libs_compare::near(got, e[1 + i])) g_eventsBad = true;
    }
    std::memcpy(&rect, &e[1 + nargs], 16);
}
}  // namespace

namespace gsys {
void CalcOccluderRectMode1(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& center, f32) {
    TakeRect(1, proj, rect, &center.x, nullptr);
}
void CalcOccluderRectMode2(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& center,
                           const nn::util::Float3& radius) {
    TakeRect(2, proj, rect, &center.x, &radius.x);
}
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(R, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != R) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, rects = 0;
    gsys::VfxGsysGlobals g;
    g.pGsys = reinterpret_cast<const gsys::VfxGsysState*>(R + GSYSF - 0x300);
    g.pDefaults = reinterpret_cast<const gsys::VfxGsysDefaults*>(R + DEFF - 0x13c);
    const auto* occ = reinterpret_cast<const gsys::GridOccluder*>(R + O);
    g_proj = &occ->currentProj;
    std::vector<uint8_t> before(SIZE);
    std::vector<std::vector<uint32_t>>& want = g_events;
    for (uint32_t c = 0; c < n; c++) {
        rd(R, SIZE);
        std::memcpy(before.data(), R, SIZE);
        const uint32_t present = rd32();
        want.resize(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        const uint32_t wantResult = rd32();
        rects += !want.empty();
        g_next = 0, g_eventsBad = false;
        const bool got = gsys::CullVfxEmitterSet(
            present & 1 ? reinterpret_cast<const nn::vfx::EmitterSet*>(R + ESET) : nullptr,
            present & 2 ? reinterpret_cast<const nn::vfx::EmitterSetInfo*>(R + EI) : nullptr, g, occ);
        const bool rb = static_cast<uint32_t>(got) != wantResult, mb = std::memcmp(R, before.data(), SIZE) != 0;
        const bool eb = g_eventsBad || g_next != want.size();
        if (rb || mb || eb) {
            bad++;
            if (shown++ < 8)
                std::printf("case %u: libs %d engine %u%s%s\n", c, got, wantResult, mb ? " memory" : "", eb ? " rect calls" : "");
        }
    }
    std::printf("mode 1/2 rect: %u cases with the engine's rect projection calls\n", rects);
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
