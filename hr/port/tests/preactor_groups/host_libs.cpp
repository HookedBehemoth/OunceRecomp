// The libs side of the collected placements' sort and grouping: game::PreActorRenderer::SortSlots and GroupSlots
// (libs/src/game/game_PreActorRenderer.cpp) on emu.py's objects, in place; the region after the call must be equal.
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "game/game_PreActorRenderer.h"

int main(int argc, char** argv) {
    constexpr size_t kSize = 0x4000;
    uint8_t* const data = reinterpret_cast<uint8_t*>(0x10000000ull);
    if (argc < 2) return 2;
    if (mmap(data, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n, bad = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    std::vector<uint8_t> after(kSize);
    for (uint32_t c = 0; c < n; c++) {
        if (std::fread(data, kSize, 1, f) != 1 || std::fread(after.data(), kSize, 1, f) != 1) return 2;
        auto& renderer = *reinterpret_cast<game::PreActorRenderer*>(data);
        renderer.SortSlots();
        renderer.GroupSlots();
        for (size_t i = 0; i < kSize; i++)
            if (data[i] != after[i]) {
                if (bad++ < 12) std::printf("case %u: data at %zx\n", c, i);
                break;
            }
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
