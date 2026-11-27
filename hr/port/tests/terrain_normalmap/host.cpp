// Runs hr/port/terrain/normalmap_draw.cpp's tera_normalmap_blocks on the cases emu.py wrote and compares the six
// blocks with the engine's bitwise (block 2 is the immediate zeros 0x809f2a08 / 0x809f2a3c, written as zeros by emu.py).
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/terrain_normalmap/host.cpp
//        hr/port/terrain/normalmap_draw.cpp -o <scratch>/tnm_host
// Run: <scratch>/tnm_host <cases.bin>
#include <cstdio>
#include <cstring>

#include "port/terrain/normalmap_draw.h"

int main(int argc, char** argv) {
    FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    uint32_t n;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    uint32_t bad = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t s;
        uint16_t ow, iw;
        uint32_t want[6][4];
        if (std::fread(&s, 4, 1, f) != 1 || std::fread(&ow, 2, 1, f) != 1 || std::fread(&iw, 2, 1, f) != 1 ||
            std::fread(want, 4, 24, f) != 24)
            return 3;
        float sf;
        std::memcpy(&sf, &s, 4);
        const auto got = hr::port::terrain::tera_normalmap_blocks(sf, ow, iw);
        if (std::memcmp(got.block, want, sizeof want) != 0) {
            if (bad < 8) {
                std::printf("case %u: s %08x out %u in %u differs\n", i, s, ow, iw);
                for (int b = 0; b < 6; b++)
                    for (int c = 0; c < 4; c++) {
                        uint32_t g;
                        std::memcpy(&g, &got.block[b][c], 4);
                        if (g != want[b][c]) std::printf("  block %d.%d engine %08x port %08x\n", b, c, want[b][c], g);
                    }
            }
            bad++;
        }
    }
    std::printf("normalmap blocks: %u cases, %u differ\n", n, bad);
    return bad ? 1 : 0;
}
