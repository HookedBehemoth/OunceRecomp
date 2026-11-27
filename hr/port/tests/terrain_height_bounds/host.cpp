// Compares hr/port/terrain/height_bounds.cpp with the engine's f_83a71270, f_802fa780, f_802fa900, f_83a71300
// (format 0x14), f_83a72dc0 and f_83a72a40 under unicorn (emu.py): the data region is mapped at the emulator's address,
// the port runs on the case's region, and the result word, the hook log (f_83ac87d0's address and answer, f_8093dc50's
// block without its stack word +0xc) and the region after the call are compared bitwise. f_83a71300 cases of another
// format only check that the port hands them to tera_height_bounds_build_engine. Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/terrain_height_bounds/host.cpp
//       hr/port/terrain/height_bounds.cpp -o <scratch>/hb
// Run: <scratch>/hb <cases.bin> (work/re/oot/export/image.bin read for the format table g_83f47b44)
#include <sys/mman.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/terrain/height_bounds.h"

using namespace hr::port::terrain;

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegionMax = 0x100000;
std::vector<uint8_t> g_image;

struct Log {
    uint32_t id;
    uint64_t a, b;
    uint8_t block[32];
    bool operator==(const Log& o) const {
        return id == o.id && a == o.a && b == o.b && !std::memcmp(block, o.block, 32);
    }
};
std::vector<Log> g_log;
const std::vector<Log>* g_engine = nullptr;
bool g_engine_build = false;
}  // namespace

namespace hr::port::terrain {
const uint8_t* tera_texture_format_info(uint32_t format) {
    return g_image.data() + (0x83f47b44u - 0x80000000u) + 21u * format;
}
uint32_t tera_height_bounds_build_engine(const uint8_t*, uint8_t*, uint32_t, const uint8_t*, uint32_t, const uint8_t*) {
    g_engine_build = true;
    return 1;
}
uint32_t tera_resident_test(uint64_t address) {
    uint64_t v = 0;
    for (const Log& e : *g_engine)
        if (e.id == 1) v = e.b;
    Log l{1, address, v, {}};
    g_log.push_back(l);
    return (uint32_t)v;
}
void tera_range_job_post(const uint8_t* block) {
    Log l{2, 0, 0, {}};
    std::memcpy(l.block, block, 32);
    std::memset(l.block + 0xc, 0, 4);
    g_log.push_back(l);
}
}  // namespace hr::port::terrain

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    {
        FILE* im = std::fopen("work/re/oot/export/image.bin", "rb");
        if (!im) return 2;
        std::fseek(im, 0, SEEK_END);
        g_image.resize(std::ftell(im));
        std::fseek(im, 0, SEEK_SET);
        if (std::fread(g_image.data(), g_image.size(), 1, im) != 1) return 2;
        std::fclose(im);
    }
    uint8_t* data = (uint8_t*)kData;
    if (mmap(data, kRegionMax, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, counts[6] = {}, other = 0;
    rd(&n, 4);
    std::vector<uint8_t> after;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind, R;
        rd(&kind, 4), rd(&R, 4);
        if (R > kRegionMax || kind > 5) return 2;
        rd(data, R);
        uint64_t a[6], x0;
        rd(a, sizeof a);
        rd(&x0, 8);
        uint32_t nlog;
        rd(&nlog, 4);
        std::vector<Log> elog(nlog);
        for (Log& e : elog) rd(&e.id, 4), rd(&e.a, 8), rd(&e.b, 8), rd(e.block, 32);
        after.resize(R);
        rd(after.data(), R);
        counts[kind]++;
        g_log.clear();
        g_engine = &elog;
        g_engine_build = false;
        auto p = [&](int i) { return (uint8_t*)(uintptr_t)a[i]; };
        bool same = true, skip = false;
        switch (kind) {
        case 0: tera_height_bounds_layout(p(0), (TeraBoundsLayout*)p(1), p(2)); break;
        case 1: same = tera_cpu_image_header(p(1), p(2), p(3)) == (uint32_t)x0; break;
        case 2: tera_height_bounds_header(p(0), p(1), p(2), p(3)); break;
        case 3:
            same = tera_height_bounds_build(p(0), p(1), (uint32_t)a[2], p(3), (uint32_t)a[4], p(5)) == (uint32_t)x0;
            if (g_engine_build) skip = true, other++;
            break;
        case 4: same = tera_height_range_from_record((TeraResource*)p(1), p(2)) == (uint32_t)x0; break;
        case 5: tera_height_range_merge(p(0), (TeraNode*)p(1), p(2), p(3)); break;
        }
        if (skip) continue;
        if (!(g_log == elog)) same = false;
        if (std::memcmp(data, after.data(), R)) same = false;
        if (!same && bad++ < 10) {
            size_t at = 0;
            while (at < R && data[at] == after[at]) at++;
            std::printf("case %u (kind %u) differs (first region byte %#zx: port %02x engine %02x; log %zu / %zu)\n", c,
                        kind, at, at < R ? data[at] : 0, at < R ? after[at] : 0, g_log.size(), elog.size());
        }
    }
    std::printf("%u cases (layout %u, header %u, header+levels %u, build %u (%u other formats, handed over), record %u, "
                "merge %u), %u differ\n", n, counts[0], counts[1], counts[2], counts[3], other, counts[4], counts[5], bad);
    return bad != 0;
}
