// The libs/ variant of host.cpp: compares agl::BuildViewFrustumClusterHeader (libs/src/agl/agl_ViewFrustumCluster.cpp)
// with the engine's f_800759b0 from emu.py: Z exactly, the 0x90-byte header word for word with libs_compare's float
// tolerance (the words it does not write pass through from the object, as in the engine).
// Knife edge: Z is trunc(s) + 1 with s = log(far / near) / log(slice ratio); when s (recomputed in double) sits within
// 1e-4 of an integer, a tolerance-level float difference legitimately moves Z by one (and the far plane with it): such
// cases are counted apart ("knife-edge").
// Build and run: LIBS=1 hr/port/tests/run.sh view_frustum_cluster_header [seed]
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "agl/agl_ViewFrustumCluster.h"
#include "port/tests/libs_compare.h"

// The header's computed floats: +0x20..+0x37, +0x40, +0x44, +0x50..+0x5b; the rest are counts, flags and copies
static bool is_float(size_t w) { return (w >= 8 && w < 14) || w == 16 || w == 17 || (w >= 20 && w < 23); }

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0;
    if (std::fread(&n, 4, 1, f) != 1) return 2;
    uint32_t differ = 0, inexact = 0, edge = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t any = 0;
        uint8_t o[0x600], zb[4], hb[0x90];
        if (std::fread(&any, 4, 1, f) != 1 || std::fread(o, sizeof o, 1, f) != 1 || std::fread(zb, 4, 1, f) != 1 ||
            std::fread(hb, sizeof hb, 1, f) != 1)
            return 2;
        auto w = [&](uint32_t a) { uint32_t v; std::memcpy(&v, o + a, 4); return v; };
        auto fl = [&](uint32_t a) { float v; std::memcpy(&v, o + a, 4); return v; };
        agl::ViewFrustumClusterParams p;
        p.flags = w(0), p.maxZ = static_cast<s32>(w(0xc)), p.sizeX = static_cast<s32>(w(0x10));
        p.sizeY = static_cast<s32>(w(0x14)), p.types = o[0x24], p.listStride = w(0x28);
        p.nearLimit = fl(0x34), p.farLimit = fl(0x38), p.flags3c = w(0x3c), p.depthMinMm = w(0x44);
        p.depthMaxMm = w(0x48), p.projScaleX = fl(0x1b8), p.projScaleY = fl(0x1cc), p.nearZ = fl(0x238);
        p.farZ = fl(0x23c), p.tanHalfFovy = fl(0x24c);
        agl::ViewFrustumClusterHeader h;
        std::memcpy(&h, o + 0x390, sizeof h);
        const s32 z = agl::BuildViewFrustumClusterHeader(p, any & 1, h);
        s32 ez;
        std::memcpy(&ez, zb, 4);
        std::vector<uint32_t> got(0x24), want(0x24);
        std::memcpy(got.data(), &h, 0x90);
        std::memcpy(want.data(), hb, 0x90);
        const int cmp = libs_compare::compare(got, want, is_float);
        if (z == ez && cmp == 1) inexact++;
        if (z == ez && cmp != 2) continue;
        if (z != ez) {
            float e[0x24];
            std::memcpy(e, hb, 0x90);
            // e[0x2c / 4] = 1 / log(ratio), e[0x30 / 4] = -1 / near', e[0x58 / 4] = far'
            const double s = std::log(-(static_cast<double>(e[0x58 / 4]) * e[0x30 / 4])) * e[0x2c / 4];
            if (std::isfinite(s) && std::fabs(s - std::round(s)) < 1e-4 * std::fmax(1.0, std::fabs(s))) {
                edge++;
                continue;
            }
        }
        if (differ++ < 8) {
            std::printf("case %u: Z %d / engine %d\n", i, z, ez);
            for (uint32_t k = 0; k < 0x24; k++)
                if (got[k] != want[k] && !(is_float(k) && libs_compare::near(got[k], want[k])))
                    std::printf("  +0x%x: libs %08x engine %08x\n", 4 * k, got[k], want[k]);
        }
    }
    std::printf("knife-edge: %u (Z within 1e-4 of a slice boundary)\n", edge);
    libs_compare::summary(n - edge, differ, inexact);
    return differ ? 1 : 0;
}
