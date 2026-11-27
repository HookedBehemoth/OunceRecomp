// Compares hr/port/model/shape_item_getters.cpp with the engine's results from emu.py. Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/shape_item_getters/host.cpp
//       hr/port/model/shape_item_getters.cpp -o host
#include <cstdio>
#include <cstdlib>

#include "port/model/shape_item_getters.h"

using namespace hr::port::model;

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
        ModelUnitSetup unit;
        unit.shape_count = count;
        unit.items = reinterpret_cast<ShapeItemObject**>(words + kW);
        const bool ok = (uint32_t)model_shape_item_count_default(unit) == r0 &&
                        reinterpret_cast<uint64_t>(model_shape_item_get_default(unit, k)) == r1 &&
                        reinterpret_cast<uint64_t>(model_shape_item_get_b_default(unit, k)) == r2;
        if (!ok && bad++ < 10) std::printf("case %u differs (k %d)\n", c, k);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
