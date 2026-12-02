// The libs/ variant of host.cpp: compares tera::LodRatios, tera::LodRangesScale, tera::ViewRangesUpdate and
// tera::ViewSetSize (libs/src/tera/tera_Height.cpp) with the engine's from emu.py: the engine calls in order (the
// stages' ranges, the mesh select, the resolution store; exact) and every word of the region after the call
// (libs_compare: floats within tolerance, integers exact). The region is mapped at the emulator's address and used in
// place (tera::DrawView, tera::Scene and tera::LodRanges have the engine's layouts).
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_view_ranges [seed]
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
constexpr size_t kRegion = 0x4000;
struct Log {
    uint32_t id;
    uint64_t a, b;
    bool operator==(const Log& o) const { return id == o.id && a == o.a && b == o.b; }
};
std::vector<Log> g_log;

/// libs_compare reads a denormal as an integer; here every word the functions write is a float, and the random inputs
/// make denormal ranges, where the engine's fused multiply-add rounds one ulp apart from libs' separate operations.
/// Two such words (denormal or zero, both of the same sign) within the absolute tolerance are close.
bool near_ranges(uint32_t a, uint32_t b) {
    if (libs_compare::near(a, b)) return true;
    float x, y;
    std::memcpy(&x, &a, 4), std::memcpy(&y, &b, 4);
    const bool tiny = std::fpclassify(x) == FP_SUBNORMAL || std::fpclassify(y) == FP_SUBNORMAL;
    return tiny && std::fabs(x - y) <= libs_compare::absolute && std::fabs(x) < 1e-30f && std::fabs(y) < 1e-30f;
}
int compare_ranges(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want) {
    int r = 0;
    for (size_t i = 0; i < got.size(); i++) {
        if (got[i] == want[i]) continue;
        if (!near_ranges(got[i], want[i])) return 2;
        r = 1;
    }
    return r;
}
}  // namespace

namespace tera {
LodRanges* GroundStage::GetStageRanges(void* stage) {
    g_log.push_back({1, (uint64_t)(uintptr_t)stage, 0});
    return reinterpret_cast<LodRanges*>(static_cast<uint8_t*>(stage) + 0x18);
}
void DrawView::SelectMeshes(GridMesh** meshes, u32 r) { g_log.push_back({2, (uint64_t)(uintptr_t)meshes, r}); }
void DrawView::StoreResolution(u32 value) { g_log.push_back({3, 0, value}); }
}  // namespace tera

int main(int argc, char** argv) {
    libs_compare::hasAddresses = false;   // (only named floats are compared by near, and the inputs make tiny ones)
    if (argc < 2) return 2;
    uint8_t* data = (uint8_t*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, inexact = 0, counts[4] = {};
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
        auto p = [&](int i) { return (void*)(uintptr_t)x[i]; };
        switch (kind) {
        case 0: tera::LodRatios(static_cast<float*>(p(0)), sf[0], sf[1]); break;
        case 1: tera::LodRangesScale(static_cast<tera::LodRanges*>(p(0)), static_cast<const float*>(p(1)), sf[0]); break;
        case 2: tera::ViewRangesUpdate(static_cast<tera::DrawView*>(p(0)), (uint32_t)x[1]); break;
        case 3: tera::ViewSetSize(static_cast<tera::DrawView*>(p(0)), static_cast<const tera::Scene*>(p(1)), sf[0]); break;
        }
        std::vector<uint32_t> got(kRegion / 4), want(kRegion / 4);
        std::memcpy(got.data(), data, kRegion);
        std::memcpy(want.data(), after.data(), kRegion);
        int cmp = compare_ranges(got, want);
        if (!(g_log == elog)) cmp = 2;
        if (cmp == 1) inexact++;
        if (cmp == 2 && bad++ < 10) {
            std::printf("case %u (kind %u) differs (log %zu / %zu)\n", c, kind, g_log.size(), elog.size());
            for (size_t i = 0, k = 0; i < got.size() && k < 6; i++)
                if (!near_ranges(got[i], want[i]))
                    std::printf("  +%#zx libs %08x engine %08x\n", 4 * i, got[i], want[i]), k++;
        }
    }
    std::printf("%u cases (ratios %u, scale %u, ranges update %u, set size %u), %u differ\n", n, counts[0], counts[1],
                counts[2], counts[3], bad);
    std::printf("bitwise: %u of %u not bitwise equal (within tolerance)\n", inexact, n);
    return bad != 0;
}
