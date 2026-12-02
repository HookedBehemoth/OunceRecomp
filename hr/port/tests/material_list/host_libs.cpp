// The libs/ variant of material_list: gsys::BuildShapeMaterialSlotTable (libs/src/gsys/gsys_DrawList.cpp) on the
// engine's slot layout against shape_material_list_driver's loop 0x80444424..0x80444490 (emu.py): the 23-byte slot ->
// entry table, exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh material_list [seed]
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
    constexpr int kSlots = 23;
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint8_t raw[kSlots * 0x40], before[kSlots], want[kSlots];
        rd(raw, sizeof raw); rd(before, sizeof before); rd(want, sizeof want);
        uint8_t got[kSlots];
        std::memcpy(got, before, sizeof got);
        gsys::ShapeMaterialSlot slots[kSlots];
        static_assert(sizeof slots == sizeof raw);
        std::memcpy(static_cast<void*>(slots), raw, sizeof raw);
        gsys::BuildShapeMaterialSlotTable(slots, got);
        if (std::memcmp(got, want, sizeof got) != 0 && bad++ < 10) std::printf("case %u differs\n", ci);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
