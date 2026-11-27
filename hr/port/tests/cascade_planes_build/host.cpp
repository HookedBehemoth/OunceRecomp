// Compares hr/port/shadow/cascade_planes_build.cpp with the engine's results from emu.py: the count and all 24
// planes, bit for bit (NaN by class). Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/cascade_planes_build/host.cpp
//       hr/port/shadow/cascade_planes_build.cpp -o host
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "port/shadow/cascade_planes_build.h"

using namespace hr::port;

static bool same(float a, float b) {
    if (std::isnan(a) || std::isnan(b)) return std::isnan(a) && std::isnan(b);
    uint32_t x, y;
    std::memcpy(&x, &a, 4); std::memcpy(&y, &b, 4);
    return x == y;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    uint32_t n = 0, bad = 0, total = 0, maxc = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        float view[12], proj[16], light[3], z0, z1, planes[96];
        uint8_t has; uint32_t ext; int32_t count;
        rd(view, 48); rd(proj, 64); rd(light, 12); rd(&has, 1); rd(&ext, 4); rd(&z0, 4); rd(&z1, 4); rd(&count, 4);
        rd(planes, sizeof planes);
        cull::ShadowCascadePlanes out;
        out.plane_count = count;
        std::memcpy(out.planes, planes, sizeof planes);
        shadow::cascade_planes_build(out, view, proj, has ? light : nullptr, ext, z0, z1);
        int32_t rc; float rp[96];
        rd(&rc, 4); rd(rp, sizeof rp);
        bool ok = rc == out.plane_count;
        for (int i = 0; i < 96; i++) ok &= same(rp[i], (&out.planes[0][0])[i]);
        total += uint32_t(rc - count);
        if (uint32_t(rc - count) > maxc) maxc = uint32_t(rc - count);
        if (!ok && bad++ < 10) std::printf("case %u differs (count %d -> %d, port %d)\n", c, count, rc, out.plane_count);
    }
    std::printf("%u cases, %u planes added (max %u), %u differ\n", n, total, maxc, bad);
    return bad != 0;
}
