// The libs/ variant of host.cpp: compares gsys::CullVfxEmitterSet (libs/src/gsys/gsys_VfxCallback.cpp, with
// gsys::TestOccluderSphere from gsys_Occluder.cpp) with the engine's vfx_gsys_eset_cull 0x82bf1020 from emu.py: the
// result, and that the region is left unchanged. The region is mapped at the engine's addresses and used in place: the
// emitter set, the info, the camera block and V's occluder (V+0x608 as gsys::GridOccluder, the engine's layout).
// Not modelled: the engine's occluder projection modes 1 / 2 call cull_occluder_rect_mode1 / mode2 (emu.py logs them
// as events and writes a random rectangle); libs' TestOccluderSphere projects the perspective mode only and keeps the
// fallback rectangle for the others. Cases where the engine made such a call are counted apart ("mode 1/2 rect"), not
// compared.
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_gsys_cull [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_VfxCallback.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x8000;
constexpr uintptr_t ESET = 0x0000, EI = 0x400, O = 0x4000, DEFF = 0x5f00, GSYSF = 0x5f80;
uint8_t* const R = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(R, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != R) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, unmodelled = 0;
    gsys::VfxGsysGlobals g;
    g.pGsys = reinterpret_cast<const gsys::VfxGsysState*>(R + GSYSF - 0x300);
    g.pDefaults = reinterpret_cast<const gsys::VfxGsysDefaults*>(R + DEFF - 0x13c);
    const auto* occ = reinterpret_cast<const gsys::GridOccluder*>(R + O);
    std::vector<uint8_t> before(SIZE);
    std::vector<std::vector<uint32_t>> want;
    for (uint32_t c = 0; c < n; c++) {
        rd(R, SIZE);
        std::memcpy(before.data(), R, SIZE);
        const uint32_t present = rd32();
        want.resize(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        const uint32_t wantResult = rd32();
        if (!want.empty()) { unmodelled++; continue; }
        const bool got = gsys::CullVfxEmitterSet(
            present & 1 ? reinterpret_cast<const nn::vfx::EmitterSet*>(R + ESET) : nullptr,
            present & 2 ? reinterpret_cast<const nn::vfx::EmitterSetInfo*>(R + EI) : nullptr, g, occ);
        const bool rb = static_cast<uint32_t>(got) != wantResult, mb = std::memcmp(R, before.data(), SIZE) != 0;
        if (rb || mb) {
            bad++;
            if (shown++ < 8) std::printf("case %u: libs %d engine %u%s\n", c, got, wantResult, mb ? " memory" : "");
        }
    }
    std::printf("mode 1/2 rect: %u cases not compared (the engine's rect projection calls)\n", unmodelled);
    std::printf("%u cases, %u differ\n", n - unmodelled, bad);
    return bad != 0;
}
