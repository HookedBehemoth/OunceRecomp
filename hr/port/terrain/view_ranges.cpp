// Verified against 0x80a3c0d0..0x80a3c1d4, 0x80a3bfc0..0x80a3c0cc, 0x80a3a1f0..0x80a3a2c4 and 0x80a3a2d0..0x80a3a41c by
// line on 2026-11-27: 2 deviations fixed (and by differential test, hr/port/tests/terrain_view_ranges/).
// tera_lod_ratios 0x80a3c0d0, tera_lod_ranges_scale 0x80a3bfc0, tera_view_ranges_update 0x80a3a1f0, tera_view_set_size
// 0x80a3a2d0: see view_ranges.h. Exactness: fmul / fsub / fadd / fmadd one rounding each with the A64 NaN rules
// (port/math/a64_arith.h, operands in the instruction's order).
#include "port/terrain/view_ranges.h"

#include <cstring>

#include "port/math/a64_arith.h"

namespace hr::port::terrain {
namespace {

namespace a64 = hr::port::a64;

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

/// The stage loops' iteration count: ldrsw x8; cbz w8 (the caller tests the low word); x = x8 << 3, then subs x, #8
/// down to 0: (sign-extended count x 8 mod 2^64) / 8 iterations (a negative word gives 2^61 minus its magnitude)
uint64_t stage_iterations(const uint8_t* view) {
    return ((uint64_t)(int64_t)rd<int32_t>(view, kViewStageCount) << 3) >> 3;
}
void* const* stages(const uint8_t* view) { return rd<void* const*>(view, kViewStages); }

/// The common tail: the stages' ranges with view +0x55c, the meshes, g_84d66840, h +0x5a0 |= 0x20
/// (the count and the array read once; view +0x55c read after each stage's vfunc +0x20)
void ranges_tail(uint8_t* view, const float ratios[32]) {
    if (rd<int32_t>(view, kViewStageCount) != 0) {
        const uint64_t n = stage_iterations(view);
        void* const* st = stages(view);
        for (uint64_t i = 0; i != n; i++) {
            float* r = tera_stage_ranges(st[i]);                        // blr [vtable +0x20]
            tera_lod_ranges_scale(r, ratios, rd<float>(view, kViewStageScale));
        }
    }
    const uint32_t res = view[kViewResolution];
    tera_view_meshes_select(view + kViewMeshes, res <= 4 ? kViewMeshResolution[res] : 0x10);   // cmp x8, #4; b.hi
    tera_view_resolution_store(view[kViewResolution]);                  // reloaded after the call
    wr<uint16_t>(view, kViewFlags, (uint16_t)(rd<uint16_t>(view, kViewFlags) | 0x20));
}

}  // namespace

void tera_lod_ratios(float out[32], float m, float h) {
    float end[16];
    end[0] = 1.0f;
    end[1] = h;
    for (int k = 2; k < 16; k++) end[k] = a64::fmul(h, end[k - 1]);    // fmul s2, s1, s1; then fmul sN, s1, the previous
    out[0x78 / 4] = 0.0f;
    out[1] = 1.0f;
    out[0x7c / 4] = end[15];
    float start = a64::fmadd(end[14], m, 0.0f);                         // movi d23: +0
    out[28] = start;
    out[29] = end[14];
    for (int k = 13; k >= 1; k--) {
        start = a64::fmadd(a64::fsub(end[k], start), m, start);
        out[2 * k] = start;
        out[2 * k + 1] = end[k];
    }
    out[0] = a64::fmadd(a64::fsub(1.0f, start), m, start);
}

void tera_lod_ranges_scale(float* r, const float ratios[32], float f) {
    const float s = a64::fmul(f, r[0]);
    for (int i = 0; i < 32; i++) r[2 + i] = a64::fmul(s, ratios[i]);
}

void tera_view_ranges_update(uint8_t* view, uint32_t arg) {
    if (!(arg & 1)) {                                                   // tbz w1, #0
        wr<uint16_t>(view, kViewFlags, (uint16_t)(rd<uint16_t>(view, kViewFlags) | 0x10));
        return;
    }
    float ratios[32];
    tera_lod_ratios(ratios, rd<float>(view, kViewSplit), 0.5f);
    tera_lod_ranges_scale(reinterpret_cast<float*>(view + kViewRanges), ratios, 1.0f);
    ranges_tail(view, ratios);
}

void tera_view_set_size(uint8_t* view, uint8_t* drawer, float size) {
    const float w = a64::fmul(rd<float>(drawer, 0x20), rd<float>(drawer, 0x24));
    const float base = a64::fadd(w, w);                                 // fadd s9, s0, s0
    wr<float>(view, kViewRanges, base);
    const int32_t count = rd<int32_t>(view, kViewStageCount);
    if (size > 0.0f) {                                                  // b.le: NaN takes the other path
        wr<float>(view, kViewRanges + 4, size);
        if (count != 0) {
            const uint64_t n = stage_iterations(view);
            void* const* st = stages(view);
            for (uint64_t i = 0; i != n; i++) {
                float* r = tera_stage_ranges(st[i]);
                r[0] = base;                                            // stp s9, s8
                r[1] = size;
            }
        }
    } else if (count != 0) {
        const uint64_t n = stage_iterations(view);
        void* const* st = stages(view);
        for (uint64_t i = 0; i != n; i++) tera_stage_ranges(st[i])[0] = base;
    }
    float ratios[32];
    tera_lod_ratios(ratios, rd<float>(view, kViewSplit), 0.5f);
    tera_lod_ranges_scale(reinterpret_cast<float*>(view + kViewRanges), ratios, 1.0f);
    ranges_tail(view, ratios);
}

}  // namespace hr::port::terrain
