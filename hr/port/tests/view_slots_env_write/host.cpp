// Runs hr/port/water/view_slots_env_write.cpp's view_system_slots_env_write on the cases emu.py wrote and compares the
// slot table after the call bitwise and the crc32 of the whole data region (mapped at the address emu.py used, so the
// case pointers are valid here).
// Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -Ihr hr/port/tests/view_slots_env_write/host.cpp
//       hr/port/water/view_slots_env_write.cpp -o <scratch>/vsew_host
// Run: <scratch>/vsew_host <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/water/view_slots_env_write.h"

using namespace hr::port::water;

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x20000, kTable = 0x458;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);
const SystemTextureSet* g_set;

uint32_t crc32(const uint8_t* p, size_t n) {
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

}  // namespace

namespace hr::port::water {
const SystemTextureSet* system_texture_set() { return g_set; }
}  // namespace hr::port::water

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data)
        return std::perror("mmap"), 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    uint32_t n = 0, bad = 0;
    rd(f, n);
    std::vector<uint8_t> buf;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data, 0, kDataSize);
        uint32_t chunks = 0;
        if (!rd(f, chunks)) return 2;
        for (uint32_t k = 0; k < chunks; k++) {
            uint64_t a; uint32_t len;
            rd(f, a), rd(f, len);
            if (std::fread(reinterpret_cast<void*>(a), len, 1, f) != 1 && len) return 2;
        }
        uint64_t p[6];
        uint8_t table[kTable];
        uint32_t crc;
        if (std::fread(p, sizeof p, 1, f) != 1 || std::fread(table, kTable, 1, f) != 1 || !rd(f, crc)) return 2;
        g_set = reinterpret_cast<const SystemTextureSet*>(p[5]);
        view_system_slots_env_write(reinterpret_cast<const SlotSource*>(p[0]), reinterpret_cast<const SlotScene*>(p[1]),
                                    reinterpret_cast<const SlotCtx*>(p[2]), reinterpret_cast<ViewSystemSlots*>(p[3]),
                                    reinterpret_cast<const SlotWaterSim*>(p[4]));
        const bool ok = std::memcmp(reinterpret_cast<void*>(p[3]), table, kTable) == 0 && crc32(g_data, kDataSize) == crc;
        if (!ok && bad++ < 10) std::printf("case %u differs\n", c);
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
