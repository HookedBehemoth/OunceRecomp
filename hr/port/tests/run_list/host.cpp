// hr/port/draw/run_list.cpp's draw_run_list_intersect against the engine's 0x814e6dc0 (emu.py): the output region
// and the run count, bitwise.
// Build and run: hr/port/tests/run.sh run_list [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/draw/run_list.h"

namespace {
FILE* g_in;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, g_in) != 1) std::exit(2);
}
}  // namespace

using hr::port::draw::SubmeshRun;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_in = std::fopen(argv[1], "rb");
    if (!g_in) return 2;
    constexpr int kRuns = 16, kOut = 0x40;
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        SubmeshRun a[kRuns], b[kRuns], want[kOut], got[kOut];
        uint32_t wantRet;
        static_assert(sizeof(a) == 6 * kRuns);
        rd(a, sizeof a); rd(b, sizeof b); rd(want, sizeof want); rd(&wantRet, 4);
        std::memset(got, 0xcd, sizeof got);
        const int32_t ret = hr::port::draw::draw_run_list_intersect(got, a, b);
        if ((uint32_t)ret != wantRet || std::memcmp(got, want, sizeof got) != 0) {
            if (bad++ < 10) std::printf("case %u differs (result %d / %u)\n", ci, ret, wantRet);
        }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
