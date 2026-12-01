// The libs/ variant of host.cpp: compares tera::HeightBoundsLayout, CpuImageHeader, HeightBoundsHeader,
// HeightBoundsBuild (format 0x14), HeightRangeFromRecord and HeightRangeMerge (libs/src/tera/tera_Height.cpp) with the
// engine's from emu.py: the result word and the engine calls (the residency test and the posted job; exact) and every
// word of the region after the call (libs_compare: floats within tolerance, integers exact). Build cases of another
// format only check that libs hands them to HeightBounds::BuildFallback. The region is mapped at the emulator's
// address and used in place.
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_height_bounds [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/tests/libs_compare.h"
#include "tera/tera_Height.h"

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegionMax = 0x100000;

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

// Degenerate inputs the random cases make, counted apart (not behaviour):
// - a format past the format table (>= 95): the engine reads its table's following bytes, libs its own table's end;
// - a NaN height texel (random bytes): the engine's compare chains and std::min / std::max keep different operands;
// - a record height beyond the Q14 range (|h| x 16384 >= 2^31) or NaN: the engine's saturated conversion wraps when it
//   rounds up, libs saturates.
bool degenerate_format(const tera::Descriptor* d) { return d->format >= tera::kTextureFormatCount; }
bool degenerate_texels(const tera::Descriptor* d, const uint8_t* texels) {
    if (d->texels < 2) return false;
    const uint32_t row = d->texels + 2u * d->border;
    for (uint32_t i = 0; i < row * row; i++) {
        float v;
        std::memcpy(&v, texels + 4 * i, 4);
        if (v != v) return true;
    }
    return false;
}
bool degenerate_height(float v) { return !(std::fabs(v) * 16384.0f < 2147483648.0f); }
bool g_fallback = false;
}  // namespace

namespace tera {
u32 HeightBounds::BuildFallback(const HeightBoundsInfo*, u8*, u32, const u8*, u32, const Descriptor*) {
    g_fallback = true;
    return 1;
}
u32 Residency::IsResident(u64 address) {
    uint64_t v = 0;
    for (const Log& e : *g_engine)
        if (e.id == 1) v = e.b;
    Log l{1, address, v, {}};
    g_log.push_back(l);
    return (uint32_t)v;
}
void HeightBounds::PostRangeJob(const RangeJobArgs& job) {
    Log l{2, 0, 0, {}};
    std::memcpy(l.block, &job, 32);
    std::memset(l.block + 0xc, 0, 4);
    g_log.push_back(l);
}
}  // namespace tera

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    uint8_t* data = (uint8_t*)kData;
    if (mmap(data, kRegionMax, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, inexact = 0, counts[6] = {}, other = 0, degenerate = 0;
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
        g_fallback = false;
        auto p = [&](int i) { return (void*)(uintptr_t)a[i]; };
        using namespace tera;
        bool same = true, skip = false;
        switch (kind) {
        case 0:
            HeightBoundsLayout(static_cast<HeightBoundsInfo*>(p(0)), static_cast<BoundsLayout*>(p(1)),
                               static_cast<const Descriptor*>(p(2)));
            break;
        case 1:
            same = CpuImageHeader(static_cast<CpuImage*>(p(1)), static_cast<const ResourceData*>(p(2)),
                                  static_cast<const Descriptor*>(p(3))) == (uint32_t)x0;
            break;
        case 2:
            HeightBoundsHeader(static_cast<const HeightBoundsInfo*>(p(0)), static_cast<CpuImage*>(p(1)),
                               static_cast<const ResourceData*>(p(2)), static_cast<const Descriptor*>(p(3)));
            break;
        case 3:
            same = HeightBoundsBuild(static_cast<const HeightBoundsInfo*>(p(0)), static_cast<u8*>(p(1)), (uint32_t)a[2],
                                     static_cast<const u8*>(p(3)), (uint32_t)a[4],
                                     static_cast<const Descriptor*>(p(5))) == (uint32_t)x0;
            if (g_fallback) skip = true, other++;
            break;
        case 4:
            same = HeightRangeFromRecord(static_cast<Resource*>(p(1)), static_cast<const HeightRangeRecord*>(p(2))) ==
                   (uint32_t)x0;
            break;
        case 5:
            HeightRangeMerge(static_cast<const HeightBoundsInfo*>(p(0)), static_cast<Node*>(p(1)),
                             static_cast<const Descriptor*>(p(2)), static_cast<const RangeJobArgs*>(p(3)));
            break;
        }
        if (skip) continue;
        bool odd = false;
        if (kind == 1 || kind == 2) odd = degenerate_format(static_cast<const tera::Descriptor*>(p(3)));
        if (kind == 3) odd = degenerate_texels(static_cast<const tera::Descriptor*>(p(5)), static_cast<const uint8_t*>(p(3)));
        if (kind == 4) {
            const auto* rec = static_cast<const tera::HeightRangeRecord*>(p(2));
            odd = degenerate_height(rec->height_min) || degenerate_height(rec->height_max);
        }
        if (!(g_log == elog)) same = false;
        std::vector<uint32_t> got(R / 4), want(R / 4);
        std::memcpy(got.data(), data, R / 4 * 4);
        std::memcpy(want.data(), after.data(), R / 4 * 4);
        int cmp = libs_compare::compare(got, want);
        if (std::memcmp(data + R / 4 * 4, after.data() + R / 4 * 4, R % 4)) cmp = 2;
        if (!same) cmp = 2;
        if (cmp == 2 && odd) {
            degenerate++;
            continue;
        }
        if (cmp == 1) inexact++;
        if (cmp == 2 && bad++ < 10) {
            std::printf("case %u (kind %u) differs (log %zu / %zu)\n", c, kind, g_log.size(), elog.size());
            for (size_t i = 0, k = 0; i < got.size() && k < 6; i++)
                if (!libs_compare::near(got[i], want[i]))
                    std::printf("  +%#zx libs %08x engine %08x\n", 4 * i, got[i], want[i]), k++;
        }
    }
    std::printf("%u cases (layout %u, header %u, header+levels %u, build %u (%u other formats, handed over), record %u, "
                "merge %u), %u differ\n", n, counts[0], counts[1], counts[2], counts[3], other, counts[4], counts[5], bad);
    std::printf("bitwise: %u of %u not bitwise equal (within tolerance)\n", inexact, n);
    std::printf("degenerate: %u (a format past the table, a NaN height texel, a height beyond Q14)\n", degenerate);
    return bad != 0;
}
