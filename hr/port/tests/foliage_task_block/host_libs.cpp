// gsys::CalcFoliageTaskBlockLayout, InitFoliageTaskBlock, ParseFoliagePlacementHeader and FillFoliageTaskBlock
// (libs/src/gsys/gsys_Foliage.cpp) against the engine's block (emu.py): its members, size and every byte.
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_task_block [seed]
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Foliage.h"

int main(int argc, char** argv) {
    std::FILE* f = argc < 2 ? nullptr : std::fopen(argv[1], "rb");
    unsigned n, bad = 0;
    auto rd = [&](void* p, size_t s) { if (s && std::fread(p, s, 1, f) != 1) std::exit(2); };
    if (!f) return 2;
    rd(&n, 4);
    for (unsigned c = 0; c < n; c++) {
        u32 head[2], cap, size, members[20];
        rd(head, 8);
        std::vector<u8> file(head[1]);
        rd(file.data(), file.size());
        rd(&cap, 4);
        std::vector<gsys::FoliageParamIdSlot> slots(cap);
        rd(slots.data(), cap * sizeof slots[0]);
        rd(&size, 4);
        rd(members, sizeof members);
        std::vector<u8> want(size);
        rd(want.data(), size);

        gsys::FoliagePlacementHeader header;
        bool ok = gsys::ParseFoliagePlacementHeader(file.data(), file.size(), header);
        const bool dynamic = head[0] != 0;
        const u32 count = dynamic ? 0x400 : header.instanceCount;
        const s32 s = dynamic ? 1 : std::max<s32>(header.sWords, 1), b = dynamic ? 1 : std::max<s32>(header.bBytes, 1);
        const auto layout = gsys::CalcFoliageTaskBlockLayout(count, s, b, true);
        ok = ok && layout.size == size;
        for (u32 m = 0; m < 10; m++) ok = ok && layout.members[m].offset == members[2 * m] && layout.members[m].type == members[2 * m + 1];
        std::vector<u8> got(size);
        if (ok) {
            gsys::InitFoliageTaskBlock(layout, true, count, s, b, dynamic, got.data());
            if (!dynamic) gsys::FillFoliageTaskBlock(file.data(), header, layout, true, {slots.data(), 0, cap}, got.data());
        }
        if (!ok || got != want) {
            size_t o = 0;
            while (o < size && got[o] == want[o]) o++;
            if (bad++ < 5) std::printf("case %u (dynamic %u, version %u, %u): size %x / %x, first at %zx\n", c, head[0], header.version, header.instanceCount, layout.size, size, o);
        }
    }
    std::printf("%u cases: %u differ\n", n, bad);
    return bad != 0;
}
