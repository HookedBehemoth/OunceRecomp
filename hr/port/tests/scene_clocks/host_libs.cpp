// Compares libs' scene clocks (gsys::InitSceneClocks, SetDefaultSceneClockPeriods, SetSceneClockScale,
// AdvanceSceneClocks, libs/src/gsys/gsys_View.cpp) with the engine's code from emu.py: the flags and the constants (kinds
// 0..2) exactly, the advanced clocks with libs_compare's tolerance.
// Build and run: LIBS=1 hr/port/tests/run.sh scene_clocks [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "gsys/gsys_View.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr int kWords = 15;
void rd(std::FILE* f, void* p, size_t n) {
    if (std::fread(p, 1, n, f) != n) std::puts("short read"), std::exit(2);
}

}  // namespace

int main(int argc, char** argv) {
    std::FILE* f = argc > 1 ? std::fopen(argv[1], "rb") : nullptr;
    if (!f) return 2;
    static_assert(sizeof(gsys::SceneClocks) == 4 * kWords);   // (the words in emu.py's order)
    uint32_t n, bad = 0, inexact = 0;
    rd(f, &n, 4);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind, gate, flag, got[kWords], want[kWords];
        float step;
        gsys::SceneClocks s;
        rd(f, &kind, 4), rd(f, &gate, 4), rd(f, &flag, 4), rd(f, &step, 4), rd(f, &s, sizeof s), rd(f, want, sizeof want);
        switch (kind) {
            case 0: gsys::InitSceneClocks(s); break;
            case 1: gsys::SetDefaultSceneClockPeriods(s); break;
            case 2: gsys::SetSceneClockScale(s, static_cast<u8>(gate), flag); break;
            default: gsys::AdvanceSceneClocks(s, step);
        }
        std::memcpy(got, &s, sizeof got);
        bool differ = false, near = false;
        for (int i = 0; i < kWords; i++) {
            if (got[i] == want[i]) continue;
            near = true;
            if (kind < 3 || i < 2 || !libs_compare::near(got[i], want[i])) {
                if (!differ && bad < 8) std::printf("case %u kind %u word %d: %08x / %08x\n", c, kind, i, got[i], want[i]);
                differ = true;
            }
        }
        bad += differ, inexact += near && !differ;
    }
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
