// The libs side of the occluder's sphere rectangles: gsys::CalcOccluderRectPerspective (gsys_Occluder.cpp),
// CalcOccluderRectMode1 and CalcOccluderRectMode2 (gsys_OccluderRect.cpp) on emu.py's grids. The rectangles are integers
// and must be equal.
// Knife edge, counted apart: a case that differs and whose result changes to the engine's when the centre, the radius or
// the projection scale is off by a few ulps. A sphere whose centre is on the view's origin's vertical line (mode 1 has no
// direction there) is not exempt.
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#include "gsys/gsys_Occluder.h"

namespace {
constexpr uintptr_t D = 0x10000000;
constexpr size_t kSize = 0x1000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(D);

gsys::OccluderRect Run(uint32_t kind) {
    auto& proj = *reinterpret_cast<const gsys::GridProjSetup*>(D);
    auto& center = *reinterpret_cast<const nn::util::Float3*>(D + 0x110);
    auto& radius = *reinterpret_cast<const nn::util::Float3*>(D + 0x120);
    gsys::OccluderRect rect;
    std::memcpy(&rect, g_data + 0x100, 16);
    if (kind == 0) gsys::CalcOccluderRectPerspective(proj, rect, center, radius);
    if (kind == 1) gsys::CalcOccluderRectMode1(proj, rect, center, radius.x);
    if (kind == 2) gsys::CalcOccluderRectMode2(proj, rect, center, radius);
    return rect;
}
bool Same(const gsys::OccluderRect& a, const gsys::OccluderRect& b) { return std::memcmp(&a, &b, 16) == 0; }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0, edges = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind;
        gsys::OccluderRect want;
        static uint8_t before[kSize];
        if (std::fread(&kind, 4, 1, f) != 1 || std::fread(before, kSize, 1, f) != 1 || std::fread(&want, 16, 1, f) != 1) return 2;
        std::memcpy(g_data, before, kSize);
        const gsys::OccluderRect got = Run(kind);
        if (Same(got, want)) continue;
        bool edge = false;
        // center.xyz, radius.xyz, scaleX, scaleY
        for (size_t off : {0x110, 0x114, 0x118, 0x120, 0x124, 0x128, 0x34, 0x38})
            for (int k = -4; k <= 4 && !edge; k++) {
                std::memcpy(g_data, before, kSize);
                float v;
                std::memcpy(&v, g_data + off, 4);
                for (int i = 0; i < std::abs(k); i++) v = std::nextafter(v, k < 0 ? -INFINITY : INFINITY);
                std::memcpy(g_data + off, &v, 4);
                edge = Same(Run(kind), want);
            }
        if (edge) { edges++; continue; }
        if (bad++ < 12)
            std::printf("case %u kind %u: engine %d %d %d %d libs %d %d %d %d\n", c, kind, want.x0, want.y0, want.x1, want.y1,
                        got.x0, got.y0, got.x1, got.y1);
    }
    std::printf("%u cases, %u differ\nknife edges: %u\n", n, bad, edges);
    return bad != 0;
}
