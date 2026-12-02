// The libs/ variant of vfx_draw_entry_sort: nn::vfx::SortDrawEntries (libs/src/vfx/vfx_DrawEntrySort.cpp) against the
// engine's vfx_draw_list_sort 0x8027ce10 with its std::sort 0x812afcc0 (emu.py): the entries after the sort, every byte
// exactly (the order of equal keys included). Integers and comparisons only: no tolerance, no class apart.
// Unreached in the engine (emu.py's coverage): alignment nops; 0x812b0614 (the unguarded insertion sort's return for a
// range of 0 or 1 entries: that path has 6..23); 0x812b0dd0..0x812b0f28 (partial_sort's loop over [middle, last): the
// introsort calls it with middle == last).
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_draw_entry_sort [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/vfx/vfx_System.h"

namespace {
FILE* g_in;
void rd(void* p, size_t n) {
    if (n != 0 && std::fread(p, n, 1, g_in) != 1) std::exit(2);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_in = std::fopen(argv[1], "rb");
    if (!g_in) return 2;
    uint32_t n = 0, bad = 0;
    uint64_t entries = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint32_t count = 0;
        rd(&count, 4);
        std::vector<nn::vfx::DrawEntry> got(count), want(count);
        static_assert(sizeof(nn::vfx::DrawEntry) == 16);
        rd(got.data(), 16u * count);
        rd(want.data(), 16u * count);
        entries += count;
        nn::vfx::SortDrawEntries(got.data(), got.data() + count);
        if (count != 0 && std::memcmp(got.data(), want.data(), 16u * count) != 0) {
            if (bad++ < 10) {
                uint32_t first = 0;
                while (first < count && std::memcmp(&got[first], &want[first], 16) == 0) first++;
                std::printf("case %u (%u entries) differs from entry %u\n", ci, count, first);
            }
        }
    }
    std::printf("%llu entries sorted\n", (unsigned long long)entries);
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
