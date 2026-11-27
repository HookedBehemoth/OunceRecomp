// Compares hr/port/terrain/view_ranges.cpp with the engine's tera_lod_ratios 0x80a3c0d0, tera_lod_ranges_scale
// 0x80a3bfc0, tera_view_ranges_update 0x80a3a1f0 and tera_view_set_size 0x80a3a2d0 under unicorn (emu.py): the data
// region is mapped at the emulator's address, the port runs on the case's region, and the hook calls in order (the
// stages' vfunc +0x20, tera_view_meshes_select, the g_84d66840 store) and the region after the call are compared
// bitwise (NaN payloads included). Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/terrain_view_ranges/host.cpp
//       hr/port/terrain/view_ranges.cpp -o <scratch>/vr
// Run: <scratch>/vr <cases.bin>
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/terrain/view_ranges.h"

using namespace hr::port::terrain;

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x4000;
struct Log {
    uint32_t id;
    uint64_t a, b;
    bool operator==(const Log& o) const { return id == o.id && a == o.a && b == o.b; }
};
std::vector<Log> g_log;
}  // namespace

namespace hr::port::terrain {
float* tera_stage_ranges(void* stage) {
    g_log.push_back({1, (uint64_t)(uintptr_t)stage, 0});
    return reinterpret_cast<float*>(static_cast<uint8_t*>(stage) + 0x18);
}
void tera_view_meshes_select(uint8_t* meshes, uint32_t r) { g_log.push_back({2, (uint64_t)(uintptr_t)meshes, r}); }
void tera_view_resolution_store(uint32_t value) { g_log.push_back({3, 0, value}); }
}  // namespace hr::port::terrain

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    uint8_t* data = (uint8_t*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, counts[4] = {};
    rd(&n, 4);
    std::vector<uint8_t> after(kRegion);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind;
        rd(&kind, 4);
        if (kind > 3) return 2;
        rd(data, kRegion);
        uint64_t x[3];
        uint32_t s[3];
        rd(x, sizeof x);
        rd(s, sizeof s);
        uint32_t nlog;
        rd(&nlog, 4);
        std::vector<Log> elog(nlog);
        for (Log& e : elog) rd(&e.id, 4), rd(&e.a, 8), rd(&e.b, 8);
        rd(after.data(), kRegion);
        counts[kind]++;
        g_log.clear();
        float sf[3];
        std::memcpy(sf, s, sizeof sf);
        auto p = [&](int i) { return (uint8_t*)(uintptr_t)x[i]; };
        switch (kind) {
        case 0: tera_lod_ratios(reinterpret_cast<float*>(p(0)), sf[0], sf[1]); break;
        case 1: tera_lod_ranges_scale(reinterpret_cast<float*>(p(0)), reinterpret_cast<const float*>(p(1)), sf[0]); break;
        case 2: tera_view_ranges_update(p(0), (uint32_t)x[1]); break;
        case 3: tera_view_set_size(p(0), p(1), sf[0]); break;
        }
        const bool same = g_log == elog && !std::memcmp(data, after.data(), kRegion);
        if (!same && bad++ < 10) {
            size_t at = 0;
            while (at < kRegion && data[at] == after[at]) at++;
            std::printf("case %u (kind %u) differs (first region byte %#zx: port %02x engine %02x; log %zu / %zu)\n", c,
                        kind, at, at < kRegion ? data[at] : 0, at < kRegion ? after[at] : 0, g_log.size(), elog.size());
        }
    }
    std::printf("%u cases (ratios %u, scale %u, ranges update %u, set size %u), %u differ\n", n, counts[0], counts[1],
                counts[2], counts[3], bad);
    return bad != 0;
}
