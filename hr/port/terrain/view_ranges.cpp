// UNVERIFIED (tested by emulation: hr/port/tests/terrain_view_ranges; line verification pending)
// tera_lod_ratios 0x80a3c0d0, tera_lod_ranges_scale 0x80a3bfc0, tera_view_ranges_update 0x80a3a1f0, tera_view_set_size
// 0x80a3a2d0: see view_ranges.h. Exactness: fmul / fsub / fmadd one rounding each with the A64 NaN rules (FPCR.DN = 0:
// an input NaN made quiet, signalling first; an invalid operation the default NaN 0x7fc00000; fmadd's quiet NaN
// addend with an inf x 0 product the default NaN).
#include "port/terrain/view_ranges.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::terrain {
namespace {

constexpr uint32_t kDefaultNaN = 0x7fc00000u;

float fmul(float a, float b) {
    float n;
    if (a64_nan2(a, b, n)) return n;
    const float r = a * b;
    return std::isnan(r) ? f32_from_bits(kDefaultNaN) : r;
}
float fsub(float a, float b) {
    float n;
    if (a64_nan2(a, b, n)) return n;
    const float r = a - b;
    return std::isnan(r) ? f32_from_bits(kDefaultNaN) : r;
}
/// fmadd d, n, m, a: a + n x m, one rounding (FPMulAdd: the NaNs in the order a, n, m)
float fmadd(float n, float m, float a) {
    const bool na = std::isnan(a), nn = std::isnan(n), nm = std::isnan(m);
    const bool inf_zero = (std::isinf(n) && m == 0.0f) || (n == 0.0f && std::isinf(m));
    if (na || nn || nm) {
        const uint32_t ua = f32_bits(a), un = f32_bits(n), um = f32_bits(m);
        if (na && !(ua & 0x400000u)) return f32_from_bits(ua | 0x400000u);
        if (nn && !(un & 0x400000u)) return f32_from_bits(un | 0x400000u);
        if (nm && !(um & 0x400000u)) return f32_from_bits(um | 0x400000u);
        if (na) return inf_zero ? f32_from_bits(kDefaultNaN) : a;
        return nn ? n : m;
    }
    const float r = std::fma(n, m, a);
    return std::isnan(r) ? f32_from_bits(kDefaultNaN) : r;
}

template <typename T>
T rd(const uint8_t* p, uint64_t o) {
    T v;
    std::memcpy(&v, p + o, sizeof(T));
    return v;
}
template <typename T>
void wr(uint8_t* p, uint64_t o, T v) {
    std::memcpy(p + o, &v, sizeof(T));
}

// the view
constexpr uint32_t kViewResolution = 0x0c;    // b
constexpr uint32_t kViewSplit = 0x3c;         // s: m
constexpr uint32_t kViewRanges = 0x44;        // the view's own ranges block (+0x48 its r[1])
constexpr uint32_t kViewStageCount = 0xf0;    // w (ldrsw)
constexpr uint32_t kViewStages = 0xf8;        // x: the stage array
constexpr uint32_t kViewMeshes = 0x128;
constexpr uint32_t kViewStageScale = 0x55c;   // s: f of the stages
constexpr uint32_t kViewFlags = 0x5a0;        // h

/// g_83f8e73c: the grid resolution of b view+0xc (0..4)
constexpr uint32_t kViewMeshResolution[5] = {4, 8, 16, 32, 64};

/// The stage loops' count: ldrsw, cbz on the low word, then x8 x 8 counted down by 8 to 0 (a negative word: 2^64 / 8
/// minus the magnitude, as the code does)
/// (the count and the array are read once per loop; view +0x55c on every stage)
uint64_t stage_count(const uint8_t* view) { return (uint64_t)(int64_t)rd<int32_t>(view, kViewStageCount); }
void* const* stages(const uint8_t* view) { return rd<void* const*>(view, kViewStages); }

/// The common tail: the stages' ranges with view +0x55c, the meshes, g_84d66840, h +0x5a0 |= 0x20
void ranges_tail(uint8_t* view, const float ratios[32]) {
    const uint64_t n = stage_count(view);
    if ((uint32_t)n != 0) {
        void* const* st = stages(view);
        for (uint64_t i = 0; i != n; i++)
            tera_lod_ranges_scale(tera_stage_ranges(st[i]), ratios, rd<float>(view, kViewStageScale));
    }
    const uint32_t res = view[kViewResolution];
    tera_view_meshes_select(view + kViewMeshes, res <= 4 ? kViewMeshResolution[res] : 0x10);
    tera_view_resolution_store(view[kViewResolution]);
    wr<uint16_t>(view, kViewFlags, (uint16_t)(rd<uint16_t>(view, kViewFlags) | 0x20));
}

}  // namespace

void tera_lod_ratios(float out[32], float m, float h) {
    float end[16];
    end[0] = 1.0f;
    end[1] = h;
    for (int k = 2; k < 16; k++) end[k] = fmul(h, end[k - 1]);    // s2 = h x h, then h x the previous
    out[0x78 / 4] = 0.0f;
    out[1] = 1.0f;
    out[0x7c / 4] = end[15];
    float start = fmadd(end[14], m, 0.0f);                         // movi: +0
    out[28] = start;
    out[29] = end[14];
    for (int k = 13; k >= 1; k--) {
        start = fmadd(fsub(end[k], start), m, start);
        out[2 * k] = start;
        out[2 * k + 1] = end[k];
    }
    out[0] = fmadd(fsub(1.0f, start), m, start);
}

void tera_lod_ranges_scale(float* r, const float ratios[32], float f) {
    const float s = fmul(f, r[0]);
    for (int i = 0; i < 32; i++) r[2 + i] = fmul(s, ratios[i]);
}

void tera_view_ranges_update(uint8_t* view, uint32_t arg) {
    if (!(arg & 1)) {
        wr<uint16_t>(view, kViewFlags, (uint16_t)(rd<uint16_t>(view, kViewFlags) | 0x10));
        return;
    }
    float ratios[32];
    tera_lod_ratios(ratios, rd<float>(view, kViewSplit), 0.5f);
    tera_lod_ranges_scale(reinterpret_cast<float*>(view + kViewRanges), ratios, 1.0f);
    ranges_tail(view, ratios);
}

void tera_view_set_size(uint8_t* view, uint8_t* drawer, float size) {
    const float w = fmul(rd<float>(drawer, 0x20), rd<float>(drawer, 0x24));
    const float base = [&] {    // fadd s9, s0, s0
        float n;
        if (a64_nan2(w, w, n)) return n;
        const float r = w + w;
        return r;
    }();
    wr<float>(view, kViewRanges, base);
    const uint64_t n = stage_count(view);
    if (size > 0.0f) {                                              // b.le: NaN takes the other path
        wr<float>(view, kViewRanges + 4, size);
        if ((uint32_t)n != 0) {
            void* const* st = stages(view);
            for (uint64_t i = 0; i != n; i++) {
                float* r = tera_stage_ranges(st[i]);
                r[0] = base;
                r[1] = size;
            }
        }
    } else if ((uint32_t)n != 0) {
        void* const* st = stages(view);
        for (uint64_t i = 0; i != n; i++) tera_stage_ranges(st[i])[0] = base;
    }
    float ratios[32];
    tera_lod_ratios(ratios, rd<float>(view, kViewSplit), 0.5f);
    tera_lod_ranges_scale(reinterpret_cast<float*>(view + kViewRanges), ratios, 1.0f);
    ranges_tail(view, ratios);
}

}  // namespace hr::port::terrain
