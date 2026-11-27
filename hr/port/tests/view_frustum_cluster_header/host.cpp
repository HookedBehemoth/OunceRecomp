// The host side of tests/view_frustum_cluster_header: per case, the port's header and Z from the object's bytes
// (render/view_frustum_cluster_header.h) against the engine's, bitwise.
// Usage: host <cases.bin>
#include <cstdio>
#include <cstring>
#include <vector>

#include "port/render/view_frustum_cluster_header.h"

using namespace hr::port::render;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0;
    if (std::fread(&n, 4, 1, f) != 1) return 2;
    uint32_t differ = 0, gated = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t any = 0;
        uint8_t o[0x600], zb[4], hb[0x90];
        if (std::fread(&any, 4, 1, f) != 1 || std::fread(o, sizeof o, 1, f) != 1 || std::fread(zb, 4, 1, f) != 1 ||
            std::fread(hb, sizeof hb, 1, f) != 1)
            return 2;
        auto w = [&](uint32_t a) { uint32_t v; std::memcpy(&v, o + a, 4); return v; };
        auto fl = [&](uint32_t a) { float v; std::memcpy(&v, o + a, 4); return v; };
        ClusterHeaderInput in;
        in.flags = w(0), in.max_z = (int32_t)w(0xc), in.size_x = (int32_t)w(0x10), in.size_y = (int32_t)w(0x14);
        in.types = o[0x24], in.word_28 = w(0x28), in.near_limit = fl(0x34), in.far_limit = fl(0x38), in.word_3c = w(0x3c);
        in.depth_min = w(0x44), in.depth_max = w(0x48), in.proj_1b8 = fl(0x1b8), in.proj_1cc = fl(0x1cc);
        in.near = fl(0x238), in.far = fl(0x23c), in.t = fl(0x24c);
        uint32_t h[kClusterHeaderWords];
        std::memcpy(h, o + 0x390, sizeof h);
        const int32_t z = view_frustum_cluster_header(in, any & 1, h);
        gated += !(any & 1) || !(in.flags & 2);
        int32_t ez;
        std::memcpy(&ez, zb, 4);
        if (z != ez || std::memcmp(h, hb, sizeof h) != 0) {
            if (differ++ < 8) {
                std::printf("case %u: Z %d / engine %d\n", i, z, ez);
                for (uint32_t k = 0; k < kClusterHeaderWords; k++) {
                    uint32_t e;
                    std::memcpy(&e, hb + 4 * k, 4);
                    if (e != h[k]) std::printf("  +0x%x: port %08x engine %08x\n", 0x390 + 4 * k, h[k], e);
                }
            }
        }
    }
    std::printf("gated: %u of the cases took the 1x1x1 path\n", gated);
    std::printf("view_frustum_cluster_header: %u cases, %u differ\n", n, differ);
    return differ ? 1 : 0;
}
