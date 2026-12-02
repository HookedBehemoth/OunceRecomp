// The libs/ variant of run_list_bound: gsys::GetRunListIntersectBound (libs/src/gsys/gsys_DrawList.cpp) against the
// engine's draw_run_list_bound 0x835b4c50 (emu.py), exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh run_list_bound [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_DrawList.h"

namespace {
FILE* g_in;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, g_in) != 1) std::exit(2);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_in = std::fopen(argv[1], "rb");
    if (!g_in) return 2;
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        int32_t lods, subs, want;
        rd(&lods, 4); rd(&subs, 4); rd(&want, 4);
        const int32_t got = gsys::GetRunListIntersectBound(lods, subs);
        if (got != want && bad++ < 10) std::printf("case %u differs (%d, %d: %d / %d)\n", ci, lods, subs, got, want);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
