// Compares hr/port/foliage/gather_list_reset.cpp's gather_list_flip and gather_list_counts_reset with the engine's
// results from emu.py: cur after the flip, the selected block, and every ring block's data bytes. Build (repository
// root):
//   g++ -std=c++20 -O2 -Ihr hr/port/tests/gather_list_reset/host.cpp hr/port/foliage/gather_list_reset.cpp -o host
#include <cstdio>
#include <vector>

#include "port/foliage/gather_list_reset.h"

using namespace hr::port::foliage;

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
            GatherList l;
            l.flag = (uint8_t)flag;
            l.ring_count = rc;
            l.cur = cur;
            l.ring.resize(ring_n);
            std::vector<std::vector<BlockMember>> mems(nring);
            for (uint32_t k = 0; k < nring; k++)
                for (int m = 0; m < 14; m++) mems[k].push_back(BlockMember{rd<uint32_t>(), 0});
            for (uint32_t k = 0; k < nring; k++)
                if (std::fread(data[k].data(), 1, kSize, f) != kSize) throw 1;
            for (uint32_t k = 0; k < ring_n; k++) l.ring[k] = GatherBlock{data[k].data(), mems[k]};
            const uint32_t want_cur = rd<uint32_t>(), want_sel = rd<uint32_t>();
            // (ring_n 0: the engine selects ring[0], which exists in memory; the port's ring then holds that block)
            if (ring_n == 0) l.ring.push_back(GatherBlock{data[0].data(), mems[0]});
            const uint32_t sel = gather_list_flip(l);
            flips += l.cur != cur;
            flagged += l.flag == 1;
            gather_list_counts_reset(l);
            bool same = l.cur == want_cur && sel == want_sel;
            for (uint32_t k = 0; k < nring; k++) {
                std::vector<uint8_t> want(kSize);
                if (std::fread(want.data(), 1, kSize, f) != kSize) throw 1;
                same = same && want == data[k];
            }
            if (!same && bad++ < 10) std::printf("case %u: cur %u/%u sel %u/%u\n", c, l.cur, want_cur, sel, want_sel);
        }
    } catch (int) {
        std::printf("short file\n");
        return 2;
    }
    std::printf("%u cases (%u flipped, %u with byte [L] == 1), %u differ\n", n, flips, flagged, bad);
    return bad != 0;
}
