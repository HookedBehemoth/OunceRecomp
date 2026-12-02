// The libs/ variant of host.cpp: compares gsys::SetupUnit's GetShapeItemCount / GetShapeItem / GetShapeItemB defaults
// (libs/include/gsys/gsys_ModelUnit.h) with the engine's model_shape_item_count, model_shape_item_get and
// model_shape_item_get_b from emu.py (k in [-16, 16] around the item array's middle).
// Build and run: LIBS=1 hr/port/tests/run.sh shape_item_getters [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "gsys/gsys_ModelUnit.h"

// (the unit's allocations, its vtable's other entries: not called)
namespace gsys {
SetupShapeItem* CreateModelShapeItem(SetupUnit&, s32, void*) { std::abort(); }
void CreateModelInstancing(SetupUnit&, const void*, SetupAllocContext*) { std::abort(); }
u8* AllocModelViewRunBuffer(SetupUnit&, void*) { std::abort(); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    uint32_t n = 0, bad = 0;
    rd(&n, 4);
    constexpr int kW = 16;
    for (uint32_t c = 0; c < n; c++) {
        uint16_t count; int32_t k; uint64_t words[2 * kW + 1]; uint32_t r0; uint64_t r1, r2;
        rd(&count, 2); rd(&k, 4); rd(words, sizeof words); rd(&r0, 4); rd(&r1, 8); rd(&r2, 8);
        gsys::SetupUnit unit;
        unit.shapeCount = count;
        unit.ppItems = reinterpret_cast<gsys::SetupShapeItem* const*>(words + kW);
        const gsys::SetupUnit& u = unit;
        const bool ok = (uint32_t)u.GetShapeItemCount() == r0 &&
                        reinterpret_cast<uint64_t>(u.GetShapeItem(k)) == r1 &&
                        reinterpret_cast<uint64_t>(u.GetShapeItemB(k)) == r2;
        if (!ok && bad++ < 10) std::printf("case %u differs (k %d)\n", c, k);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
