// The libs/ variant of host.cpp: gsys::SunShadowQuality::UpdateSplits (libs/src/gsys/gsys_SunShadow.cpp) on the same
// regions (the libs types have the engine's layout: the regions are used in place, the guest pointers put to host
// pointers first), every mutable region compared with the engine's word by word (the float fields within
// libs_compare's tolerance, the others exactly), and
// the target refreshes in order. The engine's debug prints (formatted into a string it drops) are not in libs: the
// log's print entries are not compared.
// Set apart (not counted): cases whose comparison fails with a special float (an infinity, NaN, a denormal or a value
// past 1e18) among the floats the update computes with (the quality settings, the camera's near, far and
// tan(fovy / 2) and, with the clip planes, inverse view, the focus record's focus and shadow ratio, the depth range
// and depth): NaN and overflow results and their float-to-integer
// conversions; and cases whose map size (an integer from a float product, rounded toward zero, with a ratio strictly
// between 0 and 1) is within 1e-4 of an integer in double, where the order of rounding decides it.
// Build and run: LIBS=1 hr/port/tests/run.sh sun_shadow_split_update [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "port/tests/libs_compare.h"

namespace {

struct Region { uint64_t base; uint32_t size; };
constexpr Region kReg[13] = {
    {0x100000, 0x108}, {0x101000, 0x30}, {0x110000, 0x19e8}, {0x120000, 3 * 0x15d0}, {0x130000, 0x60},
    {0x131000, 0x60}, {0x140000, 12 * 0x628}, {0x150000, 6 * 0x14}, {0x160000, 0x1e4}, {0x161000, 0x6a4},
    {0x170000, 0x7224}, {0x180000, 0x230}, {0x181000, 3 * 0x790},
};
constexpr int kMutable[] = {0, 1, 2, 3, 4, 5, 6, 7, 12};
alignas(16) uint8_t g_mem[13][0x4a00];
static_assert(sizeof(g_mem[0]) >= 12 * 0x628 && sizeof(g_mem[0]) >= 0x4170);
alignas(16) uint8_t g_ds[0x7230];

uint8_t* host_of(int r) { return r == 10 ? g_ds : g_mem[r]; }

/// (region, offset) of every pointer field
struct PtrField { int r; uint32_t off; };
std::vector<PtrField> ptr_fields() {
    std::vector<PtrField> v = {{0, 0x8}, {0, 0x18}, {2, 0xd60}, {2, 0x19e0}, {11, 0x228}};
    for (uint32_t i = 0; i < 3; i++)
        for (uint32_t o : {0x330u, 0x378u, 0x390u}) v.push_back({3, 0x15d0 * i + o});
    return v;
}

uint64_t to_host(uint64_t g) {
    for (int r = 0; r < 13; r++)
        if (g >= kReg[r].base && g < kReg[r].base + kReg[r].size) return reinterpret_cast<uint64_t>(host_of(r)) + (g - kReg[r].base);
    return g;
}
uint64_t to_guest(uint64_t h) {
    for (int r = 0; r < 13; r++) {
        const uint64_t b = reinterpret_cast<uint64_t>(host_of(r));
        if (h >= b && h < b + kReg[r].size) return kReg[r].base + (h - b);
    }
    return h;
}

/// The words of a region that hold floats (compared within tolerance; the others exactly)
bool is_float_word(int r, uint32_t off) {
    switch (r) {
    case 0: return (off >= 0x8c && off < 0xe0) || (off >= 0xec && off < 0x108);   // Q's floats
    case 1: return off % 0x10 < 0xc;                                          // focus, fovy ratio, shadow ratio
    case 2: return off >= 0xd88 && off < 0xe08 && (off - 0xd88) % 8 == 0;     // the skip limits
    case 4: case 5: return true;                                              // the splits and margins
    case 7: return off % 0x14 < 0x10;                                         // the clip planes
    default: return false;
    }
}

struct Log { uint32_t kind; uint64_t a; int64_t b; uint64_t c; uint64_t d[8]; };
std::vector<Log> g_log;

template <class T> T rd(FILE* f) { T v; if (std::fread(&v, sizeof v, 1, f) != 1) { std::fprintf(stderr, "short read\n"); std::exit(2); } return v; }

}  // namespace

namespace gsys {
void SunShadowTarget::RefreshDescription() { g_log.push_back({0, to_guest(reinterpret_cast<uint64_t>(this)), 0, 0, {}}); }
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    const uint32_t n = rd<uint32_t>(f);
    const auto ptrs = ptr_fields();
    uint32_t bad = 0, bad_log = 0, shown = 0, apart = 0, inexact = 0;
    std::vector<uint8_t> before[13];
    for (uint32_t c = 0; c < n; c++) {
        const uint64_t seed = rd<uint64_t>(f);
        const uint32_t view = rd<uint32_t>(f), x3 = rd<uint32_t>(f), x5 = rd<uint32_t>(f);
        uint64_t s = seed;
        for (int r = 0; r < 13; r++) {
            uint8_t* m = host_of(r);
            for (uint32_t i = 0; i < kReg[r].size; i += 8) {
                s ^= s << 13; s ^= s >> 7; s ^= s << 17;
                std::memcpy(m + i, &s, kReg[r].size - i < 8 ? kReg[r].size - i : 8);
            }
        }
        const uint32_t np = rd<uint32_t>(f);
        for (uint32_t i = 0; i < np; i++) {
            const uint8_t r = rd<uint8_t>(f);
            const uint32_t off = rd<uint32_t>(f), len = rd<uint32_t>(f);
            if (std::fread(host_of(r) + off, 1, len, f) != len) return 2;
        }
        for (int r = 0; r < 13; r++) before[r].assign(host_of(r), host_of(r) + kReg[r].size);
        std::vector<uint8_t> want[13];
        for (int r : kMutable) want[r] = before[r];
        const uint32_t nc = rd<uint32_t>(f);
        for (uint32_t i = 0; i < nc; i++) {
            const uint8_t r = rd<uint8_t>(f);
            const uint32_t off = rd<uint32_t>(f);
            want[r][off] = rd<uint8_t>(f);
        }
        std::vector<Log> want_log(rd<uint32_t>(f));
        for (auto& l : want_log) {
            l.kind = rd<uint32_t>(f); l.a = rd<uint64_t>(f); l.b = rd<int64_t>(f); l.c = rd<uint64_t>(f);
            for (auto& d : l.d) d = rd<uint64_t>(f);
        }
        // the guest pointers to host pointers
        for (const auto& p : ptrs) {
            uint64_t g;
            std::memcpy(&g, host_of(p.r) + p.off, 8);
            const uint64_t h = to_host(g);
            std::memcpy(host_of(p.r) + p.off, &h, 8);
        }
        g_log.clear();
        auto* q = reinterpret_cast<gsys::SunShadowQuality*>(host_of(0));
        const auto* cam = reinterpret_cast<const sead::Frustum*>(host_of(8));
        const auto* dr = x3 ? reinterpret_cast<const gsys::ShadowDepthRange*>(host_of(9)) : nullptr;
        const auto* ds = reinterpret_cast<const gsys::ShadowDepthSource*>(host_of(10));
        auto* b28 = x5 ? reinterpret_cast<gsys::ShadowLayoutTarget*>(host_of(11)) : nullptr;
        // (the special inputs and the map size's knife edge, from the inputs before the run)
        bool special = false, knife = false;
        {
            auto sp = [&](const uint8_t* p, uint32_t off, int nf) {
                for (int i = 0; i < nf; i++) {
                    float x;
                    std::memcpy(&x, p + off + 4 * i, 4);
                    if (!std::isfinite(x) || std::fabs(x) > 1e18f || (x != 0.0f && !std::isnormal(x))) special = true;
                }
            };
            const uint8_t* qb = host_of(0);
            // (the quality floats the update computes with; the camera's near, far and tan(fovy / 2); the view's focus
            // and shadow ratio)
            sp(qb, 0x98, 6), sp(qb, 0xb4, 4), sp(qb, 0xd0, 4), sp(qb, 0xec, 7);
            sp(host_of(8), 0x1c8, 2), sp(host_of(8), 0x1dc, 1);
            // (the camera's inverse view when the clip planes are computed: the engine's products by zero of its
            // other columns make NaN of an infinity there)
            uint32_t rflags = 0, qflags = 0;
            std::memcpy(&qflags, qb + 0x24, 4);
            if (dr) std::memcpy(&rflags, host_of(9), 4);
            if (dr && (rflags & 0x21) == 1 && (qflags & 4)) sp(host_of(8), 0xd8, 12);
            const uint32_t vc = q->viewCount;
            sp(host_of(1), 0x10 * (view < vc ? view : 0), 1), sp(host_of(1), 0x10 * (view < vc ? view : 0) + 8, 1);
            if (dr) sp(host_of(9), 0x6a0, 1);
            sp(host_of(10), 0x7220, 1);
        }
        sead::Frustum camCopy;
        std::memcpy(&camCopy, cam, 0x1e4);
        q->UpdateSplits(view, camCopy, dr, *ds, b28);
        {   // (the map size in double: within 1e-4 of an integer is a knife edge)
            const gsys::SunShadowFocusView& fv = q->pViews[view < q->viewCount ? view : 0];
            const uint16_t* sizes = &q->mapSizes[0][0] + 3 * q->qualityLevel;
            const uint32_t lowRes = (1u << 13) | (1u << 18);
            const bool lr = (q->flags & lowRes) == lowRes;
            const double lo = lr ? sizes[2] : sizes[1], hi = lr ? sizes[2] : sizes[0];
            double t = lr ? double(fv.fovyRatio) : 1.0;
            if (lr) { const double r = -1.350833 + 5.041378 * double(camCopy.tanHalfFovy); t = r > 1 ? 1 : r < 0 ? 0 : r; }
            double size = t * (int32_t)(uint32_t)(hi - lo) + lo;
            if (t != 0.0 && t != 1.0 && std::fabs(size - std::round(size)) < 1e-4 * (std::fabs(size) + 1)) knife = true;
            if ((q->flags & (1u << 23)) && q->qualityLevel != 2) {
                double x = (double(fv.shadowRatio) - q->resoRatioStart) / (double(q->resoRatioEnd) - q->resoRatioStart);
                x = x > 1 ? 1 : x < 0 ? 0 : x;
                const double s2 = (1 + x * (double(q->resoScaleMin) - 1)) * std::trunc(size);
                if (x != 0.0 && x != 1.0 && std::fabs(s2 - std::round(s2)) < 1e-4 * (std::fabs(s2) + 1)) knife = true;
            }
        }
        for (const auto& p : ptrs) {
            uint64_t h;
            std::memcpy(&h, host_of(p.r) + p.off, 8);
            const uint64_t g = to_guest(h);
            std::memcpy(host_of(p.r) + p.off, &g, 8);
        }
        int cmp = 0;
        for (int r : kMutable) {
            std::vector<uint32_t> got(kReg[r].size / 4), exp(kReg[r].size / 4);
            std::memcpy(got.data(), host_of(r), kReg[r].size), std::memcpy(exp.data(), want[r].data(), kReg[r].size);
            // (floats within tolerance, every other word exactly)
            int k = 0;
            for (size_t i = 0; i < got.size(); i++) {
                if (got[i] == exp[i]) continue;
                if (!is_float_word(r, 4 * (uint32_t)i) || !libs_compare::near(got[i], exp[i])) { k = 2; break; }
                k = 1;
            }
            if (k == 2 && shown < 10 && (getenv("SU_ALL") || (!special && !knife)))
                for (size_t i = 0; i < got.size(); i++)
                    if (got[i] != exp[i] && (!is_float_word(r, 4 * (uint32_t)i) || !libs_compare::near(got[i], exp[i]))) {
                        std::printf("case %u: region %d +0x%zx: libs %08x engine %08x\n", c, r, 4 * i, got[i], exp[i]);
                        break;
                    }
            cmp = k > cmp ? k : cmp;
        }
        // the log: the target refreshes
        std::vector<uint64_t> got_log, want_refresh;
        for (const auto& l : g_log) if (l.kind == 0) got_log.push_back(l.a);
        for (const auto& l : want_log) if (l.kind == 0) want_refresh.push_back(l.a);
        const bool log_differ = got_log != want_refresh;
        if (log_differ && shown < 10) std::printf("case %u: target refreshes differ\n", c);
        if (cmp == 2 && !log_differ && (special || knife)) { apart++; continue; }
        if (cmp == 1) inexact++;
        const bool differ = cmp == 2;
        if (differ || log_differ) shown++;
        bad += differ || log_differ;
        bad_log += log_differ;
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("(%u in the target refreshes); set apart: %u (special input or map size knife edge)\n", bad_log, apart);
    return bad != 0;
}
