// Runs gsys::FoliageGatherList::ReadBack (libs/src/gsys/gsys_FoliageGatherList.cpp) on emu.py's cases, in place at the
// emulator's address; the region after is compared: floats of the actors' directions, speeds and turns within 1e-3 (of
// themselves when large), NaN with NaN, all other bytes exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh gather_list_read [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_Env.h"

// (the test never writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

int main(int, char** argv) {
    constexpr uint64_t kD = 0x10000000, kRSize = 0x40000;
    auto* mem = reinterpret_cast<uint8_t*>(kD);
    if (mmap(mem, kRSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, runs = 0;
    rd(&n, 4);
    std::vector<uint8_t> after(kRSize);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t frames;
        rd(&frames, 4);
        for (uint32_t k = 0; k < frames; k++) {
            rd(mem, kRSize), rd(after.data(), kRSize);
            runs++;
            reinterpret_cast<gsys::FoliageGatherList*>(mem)->ReadBack(*reinterpret_cast<gsys::FoliageSystem*>(mem + 0x400),
                                                                     *reinterpret_cast<sead::Random*>(mem + 0x2400));
            bool ok = true;
            for (uint32_t o = 0; o < kRSize && ok; o += 4) {
                if (std::memcmp(mem + o, after.data() + o, 4) == 0) continue;
                float p, q;
                std::memcpy(&p, mem + o, 4), std::memcpy(&q, after.data() + o, 4);
                const bool actor = o >= 0x24400 && o < 0x28400;
                const uint32_t at = actor ? ((o - 0x24400) & 0x1fff) % 0x4c : 0;
                if (actor && ((at >= 0x28 && at < 0x38) || at == 0x44 || at == 0x48) && ((std::isnan(p) && std::isnan(q)) || std::fabs(p - q) <= 1e-3f * std::max(1.0f, std::fabs(q)))) continue;
                if (bad < 10) std::printf("case %u frame %u: region +%#x: libs %g (%08x) engine %g (%08x)\n", i, k, o, p, *(uint32_t*)(mem + o), q, *(uint32_t*)(after.data() + o));
                ok = false;
            }
            bad += !ok;
        }
    }
    std::printf("%u cases (%u frames), %u differ\n", n, runs, bad);
    return bad != 0;
}
