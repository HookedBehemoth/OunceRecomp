// Compares agl::env::CubeProbeCopy::UpdateUnitPosition (with CubeUnitPool::LinkRequest, libs/src/agl/agl_CubeMap.cpp)
// with the engine's env_cube_unit_position 0x8034d860 (and f_8034d790) from emu.py: the return value, the mutex calls in
// order and a crc32 of the whole data region afterwards. The case's bytes are mapped at the engine's addresses and used
// in place. Its one sum (the weight less 1) is exact, so everything is compared exactly.
// Build and run: LIBS=1 hr/port/tests/run.sh env_cube_unit_position [seed]
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "agl/agl_CubeMap.h"

namespace {

constexpr uintptr_t kData = 0x10000000, kSize = 0x20000, O = 0x10000000;

FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }

uint32_t crc32(const uint8_t* p, size_t n) {
    static uint32_t t[256];
    if (!t[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

std::vector<std::vector<uint32_t>> g_ev;

}  // namespace

namespace agl::env {
void CubeUnitPoolMutex::Lock() { g_ev.push_back({1, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(this) - kData)}); }
void CubeUnitPoolMutex::Unlock() { g_ev.push_back({2, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(this) - kData)}); }
}  // namespace agl::env

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(reinterpret_cast<void*>(kData), kSize, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != reinterpret_cast<void*>(kData)) {
        std::puts("mmap failed");
        return 2;
    }
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, made = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(reinterpret_cast<void*>(kData), 0, kSize);
        const uint32_t nb = rd32();
        for (uint32_t b = 0; b < nb; b++) {
            const uint32_t addr = rd32(), len = rd32();
            rd(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), len);
        }
        std::vector<std::vector<uint32_t>> want(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        const uint32_t want_ret = rd32(), want_crc = rd32();
        g_ev.clear();
        const uint32_t ret = reinterpret_cast<agl::env::CubeProbeCopy*>(O)->UpdateUnitPosition() ? 1 : 0;
        made += ret;
        const uint32_t crc = crc32(reinterpret_cast<const uint8_t*>(kData), kSize);
        if (ret != want_ret || crc != want_crc || g_ev != want) {
            bad++;
            if (shown++ < 8)
                std::printf("case %u: ret %u/%u crc %08x/%08x events %zu/%zu\n", c, ret, want_ret, crc, want_crc,
                            g_ev.size(), want.size());
        }
    }
    std::printf("requests made: %u of %u\n", made, n);
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
