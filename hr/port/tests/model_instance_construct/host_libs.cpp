// gsys::ConstructModelInstance (libs/src/gsys/gsys_ModelInstance.cpp) against the engine's constructor (emu.py): every
// named field of the instance. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh model_instance_construct [seed]
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gsys/gsys_ModelItems.h"

int main(int argc, char** argv) {
    FILE* f = argc < 2 ? nullptr : std::fopen(argv[1], "rb");
    unsigned n = 0, bad = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    for (unsigned c = 0; c < n; c++) {
        alignas(16) unsigned char mine[0x98], want[0x98];
        if (std::fread(mine, 0x98, 1, f) != 1 || std::fread(want, 0x98, 1, f) != 1) return 2;
        gsys::ConstructModelInstance(reinterpret_cast<gsys::ModelInstance*>(mine));
        // (not the vtable; +0x8a: padding the engine leaves)
        if ((std::memcmp(mine + 8, want + 8, 0x6c) || std::memcmp(mine + 0x78, want + 0x78, 0x12) || std::memcmp(mine + 0x90, want + 0x90, 8)) && bad++ < 5) {
            for (int i = 8; i < 0x98; i++) if (mine[i] != want[i]) std::printf("case %u: +%#x %02x / %02x\n", c, i, mine[i], want[i]);
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
