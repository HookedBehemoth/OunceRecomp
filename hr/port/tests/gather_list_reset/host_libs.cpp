// The libs/ variant of host.cpp: compares gsys::FoliageGatherList::SwapBuffer and ClearCounters
// (libs/src/gsys/gsys_Foliage.cpp) with the engine's results from emu.py: the list's current index after the swap, the
// selected block and every ring block's data bytes. The list, its blocks (agl::ShaderStorageBlock with their layouts)
// and the data are host objects at the engine's layouts, filled from the case.
// Build and run: LIBS=1 hr/port/tests/run.sh gather_list_reset [seed]
#include <cstdint>
#include <cstdio>
#include <vector>

#include "gsys/gsys_Foliage.h"
#include <cstdlib>
#include "gsys/gsys_Env.h"

// (the test never writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

static FILE* f;
template <class T> static T rd() {
    T v{};
    if (std::fread(&v, sizeof v, 1, f) != 1) throw 1;
    return v;
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    constexpr size_t kSize = 0x1840;
    const uint32_t n = rd<uint32_t>();
    uint32_t bad = 0, flips = 0, flagged = 0;
    try {
        for (uint32_t c = 0; c < n; c++) {
            const uint32_t nring = rd<uint32_t>(), rc = rd<uint32_t>(), cur = rd<uint32_t>(), flag = rd<uint32_t>();
            const uint32_t ring_n = rd<uint32_t>();
            rd<uint32_t>();
            std::vector<std::vector<uint8_t>> data(nring, std::vector<uint8_t>(kSize));
            std::vector<std::vector<agl::UniformBlockMember>> members(nring, std::vector<agl::UniformBlockMember>(14));
            std::vector<agl::UniformBlockLayout> layouts(nring);
            for (uint32_t k = 0; k < nring; k++)
                for (int m = 0; m < 14; m++) members[k][m].offset = rd<uint32_t>();
            for (uint32_t k = 0; k < nring; k++)
                if (std::fread(data[k].data(), 1, kSize, f) != kSize) throw 1;
            // (the engine's ring holds nring blocks; [L+0x20] counts ring_n of them, 0 selects the first)
            std::vector<agl::ShaderStorageBlock> ring(nring);
            for (uint32_t k = 0; k < nring; k++) {
                layouts[k].pMembers = members[k].data();
                ring[k].SetLayout(&layouts[k]);
                ring[k].SetCpuAddress(data[k].data());
            }
            gsys::FoliageGatherList list;
            list.kind = (uint8_t)flag;
            list.blocks.bufferCount = rc;
            list.blocks.currentIndex = cur;
            list.blocks.blockCount = ring_n;
            list.blocks.pBlocks = ring.data();
            const uint32_t want_cur = rd<uint32_t>(), want_sel = rd<uint32_t>();
            const uint32_t sel = list.SwapBuffer();
            flips += list.blocks.currentIndex != cur;
            flagged += list.kind == 1;
            list.ClearCounters();
            bool same = list.blocks.currentIndex == want_cur && sel == want_sel;
            for (uint32_t k = 0; k < nring; k++) {
                std::vector<uint8_t> want(kSize);
                if (std::fread(want.data(), 1, kSize, f) != kSize) throw 1;
                same = same && want == data[k];
            }
            if (!same && bad++ < 10)
                std::printf("case %u: cur %u/%u sel %u/%u\n", c, list.blocks.currentIndex, want_cur, sel, want_sel);
        }
    } catch (int) {
        std::printf("short file\n");
        return 2;
    }
    std::printf("%u cases (%u flipped, %u with byte [L] == 1), %u differ\n", n, flips, flagged, bad);
    return bad != 0;
}
