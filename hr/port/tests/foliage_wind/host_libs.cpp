// Tests gsys::FoliageWindSource::GetOwnWind (libs/include/gsys/gsys_Foliage.h) against f_83444850, exactly. No stubs.
// Build and run: LIBS=1 hr/port/tests/run.sh foliage_wind [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "gsys/gsys_Foliage.h"

int main(int, char** argv) {
    static gsys::FoliageWindSource source;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0;
    rd(&n, 4);
    for (uint32_t i = 0; i < n; i++) {
        int32_t index;
        uint64_t offset;
        rd(&index, 4), rd(&offset, 8);
        bad += reinterpret_cast<uintptr_t>(&source.GetOwnWind(index)) - reinterpret_cast<uintptr_t>(&source) != offset;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
