// Verified against f_83a6ce60 0x83a6ce60..0x83a6cf80, 0x83ab6450..0x83ab6578, 0x83ab6580..0x83ab6758 by line on
// 2026-11-27: NaN results moved onto math/a64_arith.h (x86 gave 0xffc00000 for the default NaN); bitwise by
// hr/port/tests/terrain_height_view/ (run.sh, seeds in tests/README.md)
// tera_cell_split f_83a6ce60, tera_height_sample_bounded 0x83ab6450, tera_height_sample 0x83ab6580 (see
// height_sample.h). Exactness: every compare is the code's (ordered: a NaN takes none of mi / gt; le is taken on NaN),
// every float operation is math/a64_arith.h's A64 instruction in the code's operand order (a NaN result is A64's: the
// operand's NaN quieted, or the default NaN 0x7fc00000), the texel offsets are 32-bit and zero-extended (madd w;
// add x, x, w / uxtw).
#include "port/terrain/height_sample.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"

namespace hr::port::terrain {
namespace {

using a64::fadd;
using a64::fdiv;
using a64::fmadd;
using a64::fmul;
using a64::fsub;

/// g_83e614b0: the u16 texel scale
constexpr float kBoundsScale = 65535.0f;
constexpr uint32_t kLevelStride = 0x20;           // add x8, x8, x9, lsl #5
constexpr uint32_t kTexelInfoFloat = 1;           // b[sampler+0xa] bit 0 (tbz w0, #0)

/// One axis of f_83a6ce60 (B0..B2, B5..B7, B11, B13 for u; B2..B4, B8..B10, B12, B14 for v)
void split_axis(float c, float n, bool clamp, int32_t* cell, float* frac) {
    if (c < 0.0f) {                                                    // fcmp s0, #0.0; b.mi
        const bool below = c < -n;                                     // fneg; fcmp; cset mi
        const float wrapped = fadd(c, n);                                  // fadd s0, s0, s2
        c = (below || clamp) ? 0.0f : wrapped;                         // orr; tst; fcsel ne (movi d2 = 0)
    } else if (fadd(c, 1.0f) > n) {                                        // fadd s4, s0, #1.0; fcmp; b.gt
        if (clamp) c = fadd(n, -1.0f);                                     // tbnz w1, #0 -> B7: fadd s2, #-1.0
        else if (!(c > fadd(n, n))) c = fsub(c, n);                      // fcmp s0, 2n; b.le (taken on NaN) -> B13
        else c = fadd(n, -1.0f);
    }
    const int32_t t = fcvtzs_w(c);                                     // fcvtzs s2, s0 / fcvtzs w8, s0
    const float tf = (float)t;                                         // scvtf s2, s2
    // fcmp s0, s2; fccmp s0, #0.0, #0, ne; cset lt: below zero and not whole (a NaN gives 1)
    const bool ne = !(c == tf);
    const bool lt = ne && !(c >= 0.0f);
    const int32_t i = (int32_t)((uint32_t)t - (lt ? 1u : 0u));        // sub w8, w8, w9
    *cell = i;
    *frac = fsub(c, (float)i);                                             // scvtf s4, w8; fsub
}

/// A level of the bounds at S + 0x20 i (S = TeraResourceData +0x4d8; the fields at S + 0x20 i + 8 ..)
struct Level {
    const uint8_t* texels;                                             // +0x08
    uint8_t stride;                                                    // +0x16
    uint16_t dim_x, dim_z;                                             // +0x18, +0x1a
    uint16_t scale_x, scale_z;                                         // +0x1c, +0x1e
    float offset_x, offset_z;                                          // +0x20, +0x24
};

Level level_at(const uint8_t* s, uint32_t index) {
    const uint8_t* l = s + (uint64_t)index * kLevelStride;
    Level r;
    std::memcpy(&r.texels, l + 0x08, 8);
    r.stride = l[0x16];
    std::memcpy(&r.dim_x, l + 0x18, 2);
    std::memcpy(&r.dim_z, l + 0x1a, 2);
    std::memcpy(&r.scale_x, l + 0x1c, 2);
    std::memcpy(&r.scale_z, l + 0x1e, 2);
    std::memcpy(&r.offset_x, l + 0x20, 4);
    std::memcpy(&r.offset_z, l + 0x24, 4);
    return r;
}

/// The bias: w[S+0x10] (level 0's size) when b[S] (the layer count, never 0) is 0, else 0 (cmp w, #0; csel eq; neg)
uint32_t neg_bias(const uint8_t* s) {
    uint32_t base;
    std::memcpy(&base, s + 0x10, 4);
    return 0u - (s[0] == 0 ? base : 0u);
}

/// The cell in texels (the scaled point split with clamp 1)
TeraCell level_cell(const Level& lv, float u, float v) {
    const float su = fmul(fadd(u, lv.offset_x), (float)lv.scale_x);          // fadd; ucvtf h; fmul
    const float sv = fmul(fadd(v, lv.offset_z), (float)lv.scale_z);
    TeraCell c;
    tera_cell_split(&c, true, su, sv, (float)lv.dim_x, (float)lv.dim_z);   // bl f_83a6ce60 (w1 = 1)
    return c;
}

/// [0, dim - 1] (cmp w, dim - 1; csel lt; cmp w, #0; csel wzr lt)
int32_t clamp_low(int32_t c, uint32_t dim) {
    const int32_t top = (int32_t)(dim - 1u);
    const int32_t r = c < top ? c : top;
    return c < 0 ? 0 : r;
}

/// The next cell: c + 1 unless it reaches dim - 1, 0 below -1 (add; cmp; csinc ge; cmn w, #1; csel wzr lt)
int32_t clamp_next(int32_t c, uint32_t dim) {
    const int32_t top = (int32_t)(dim - 1u);
    const int32_t next = (int32_t)((uint32_t)c + 1u);
    const int32_t r = next >= top ? top : next;
    return c < -1 ? 0 : r;
}

template <typename T>
T load(const uint8_t* base, uint32_t offset) {
    T v;
    std::memcpy(&v, base + (uint64_t)offset, sizeof(T));               // add x, x, w (zero-extended) / [x8, w, uxtw]
    return v;
}

float view_height(const TeraViewParams* view, float t) {
    return fmadd(fsub(view->height_hi, view->height_lo), t, view->height_lo);  // fsub; fmadd s0, s2, s0, s1
}

}  // namespace

void tera_cell_split(TeraCell* out, bool clamp, float u, float v, float size_u, float size_v) {
    split_axis(u, size_u, clamp, &out->x, &out->fx);                   // str w8, [x0]; str s0, [x0, #8]
    split_axis(v, size_v, clamp, &out->y, &out->fy);                   // str w8, [x0, #4]; str s0, [x0, #0xc]
}

float tera_height_sample_bounded(TeraHeightSamplerBounded* args, float u, float v) {
    const uint8_t* s = args->sampler->bounds;                          // [[x0]]
    const Level lv = level_at(s, *args->bound_level);                  // w[[x0+8]] (ldr w: unsigned)
    const TeraCell c = level_cell(lv, u, v);
    const int32_t y = clamp_low(c.y, lv.dim_z);
    const int32_t x = clamp_low(c.x, lv.dim_x);
    const uint32_t row = (uint32_t)y * lv.dim_x + (uint32_t)x;         // madd w8, w9, w13, w8
    const uint32_t offset = row * lv.stride + neg_bias(s);             // madd w8, w8, w15, w9
    const float top = fdiv((float)load<uint16_t>(lv.texels, offset), kBoundsScale);        // ldr h0; ucvtf; fdiv
    const float bottom = fdiv((float)load<uint16_t>(lv.texels, offset + 2u), kBoundsScale); // ldr h2, [x8, #2]
    const float t = *args->eye_t;                                      // ldr s2, [x9]
    float r = t > top ? top : t;                                       // fcmp s2, s0; fcsel s0, s0, s2, gt
    r = t < bottom ? bottom : r;                                       // fcmp s2, s1; fcsel s0, s1, s0, mi
    return view_height(args->view, r);
}

float tera_height_sample(TeraViewParams* view, TeraHeightSampler* sampler, float u, float v) {
    const uint8_t* s = sampler->bounds;                                // [x1]
    const Level lv = level_at(s, 0);
    const TeraCell c = level_cell(lv, u, v);
    const uint32_t nb = neg_bias(s);
    const int32_t y0 = clamp_low(c.y, lv.dim_z);
    const int32_t x0 = clamp_low(c.x, lv.dim_x);
    const int32_t x1 = clamp_next(c.x, lv.dim_x);
    const int32_t y1 = clamp_next(c.y, lv.dim_z);
    const uint32_t r0 = (uint32_t)y0 * lv.dim_x;                       // mul w16, w16, w11
    const uint32_t r1 = (uint32_t)y1 * lv.dim_x;                       // mul w10, w10, w11
    const uint32_t o00 = (r0 + (uint32_t)x0) * lv.stride + nb;
    const uint32_t o01 = (r0 + (uint32_t)x1) * lv.stride + nb;
    const uint32_t o10 = (r1 + (uint32_t)x0) * lv.stride + nb;
    const uint32_t o11 = (r1 + (uint32_t)x1) * lv.stride + nb;
    float h00, h01, h10, h11;
    if (sampler->texel_info & kTexelInfoFloat) {                       // B1
        h00 = load<float>(lv.texels, o00);
        h01 = load<float>(lv.texels, o01);
        h10 = load<float>(lv.texels, o10);
        h11 = load<float>(lv.texels, o11);
    } else {                                                           // B2
        h00 = fdiv((float)load<uint16_t>(lv.texels, o00), kBoundsScale);
        h01 = fdiv((float)load<uint16_t>(lv.texels, o01), kBoundsScale);
        h10 = fdiv((float)load<uint16_t>(lv.texels, o10), kBoundsScale);
        h11 = fdiv((float)load<uint16_t>(lv.texels, o11), kBoundsScale);
    }
    // B3: the bilinear filter, fused
    const float a = fmadd(fsub(h01, h00), c.fx, h00);                   // fsub s1, s1, s0; fmadd s0, s1, s4, s0
    const float b = fmadd(fsub(h11, h10), c.fx, h10);                   // fsub s1, s3, s2; fmadd s1, s1, s4, s2
    const float h = fmadd(fsub(b, a), c.fy, a);                         // fsub s1, s1, s0; fmadd s0, s1, s5, s0
    return view_height(view, h);
}

}  // namespace hr::port::terrain
