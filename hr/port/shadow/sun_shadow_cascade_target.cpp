// Verified against pass_sun_shadow_cascade 0x8028f980..0x8028fd90 by line on 2026-11-27: 0 deviations fixed
// pass_sun_shadow_cascade; the overview is in shadow/sun_shadow_cascade_target.h. Exactness: the slice is an sdiv of
// the 32-bit cascade by the byte (b.eq compares 32-bit words with the zero-extended halfword / byte); the view size
// is 1 / (float)(slice + 1) (ucvtf of the byte + 1) times the scvtf'd size; the bounds are fmaxnm (max) and fcsel gt
// (min: NaN keeps the size); the scissor's floor / ceil are fcvtzs with the fccmp corrections (NaN floors to -1 and
// ceils to 0, saturation wraps the 32-bit add / sub); fnmsub / fmadd are std::fma; the ldset bit sets are plain ORs.
#include "port/shadow/sun_shadow_cascade_target.h"

#include <cfloat>
#include <cmath>
#include <cstring>

#include "port/a64.h"

namespace hr::port::shadow {
namespace {

/// fcvtzs; scvtf; fcmp x, t; fccmp x, #0.0, #0, ne; cset lt; sub
float floor_a64(float x) {
    const int32_t t = fcvtzs_w(x);
    const bool ne = !(x == float(t));
    const bool lt = ne && (std::isnan(x) || x < 0.0f);                    // unordered sets lt
    return float(int32_t(uint32_t(t) - (lt ? 1u : 0u)));
}

/// fcvtzs; scvtf; fcmp x, t; fccmp x, #0.0, #8, ne; cset ge; add
float ceil_a64(float x) {
    const int32_t t = fcvtzs_w(x);
    const bool ne = !(x == float(t));
    const bool ge = ne && x >= 0.0f;                                      // unordered: not ge; equal: nzcv 1000
    return float(int32_t(uint32_t(t) + (ge ? 1u : 0u)));
}

float load_f32(const uint8_t* p, int i) {
    float v;
    std::memcpy(&v, p + 4 * i, 4);
    return v;
}

}  // namespace

float fmaxnm_a64(float a, float b) {
    const bool na = std::isnan(a), nb = std::isnan(b);
    if (na || nb) {
        const auto signalling = [](float v) { return std::isnan(v) && (f32_bits(v) & 0x00400000u) == 0; };
        if (signalling(a)) return f32_from_bits(f32_bits(a) | 0x00400000u);
        if (signalling(b)) return f32_from_bits(f32_bits(b) | 0x00400000u);
        if (na && nb) return a;
        return na ? b : a;
    }
    if (a == 0.0f && b == 0.0f) return (std::signbit(a) && std::signbit(b)) ? -0.0f : 0.0f;
    return a > b ? a : b;
}

ScissorRect cascade_scissor_rect(float w, float h, float margin, const float offset[2], const float scale[2]) {
    // -- 0x8028fb54..0x8028fc40
    const float x0 = floor_a64(std::fma(w, offset[0], -margin));          // fnmsub s0, s9, s0, s1
    const float sx0 = x0 < 0.0f ? 0.0f : x0;                              // fcsel mi
    const float y0 = floor_a64(std::fma(h, offset[1], -margin));          // fnmsub s0, s8, s2, s1
    const float sy0 = y0 < 0.0f ? 0.0f : y0;
    const float twice = margin + margin;                                  // fadd s1, s1, s1
    const float cx = ceil_a64(std::fma(w, scale[0], twice));              // fmadd s2, s9, s2, s1
    const float cy = ceil_a64(std::fma(h, scale[1], twice));              // fmadd s1, s8, s5, s1
    const float ex = (w < cx ? w : cx) + sx0;                             // fcsel mi; fadd
    const float ey = (h < cy ? h : cy) + sy0;
    ScissorRect r;
    const bool xlt = sx0 < ex;                                            // fcmp s4, s2; fcsel mi (both)
    r.x0 = xlt ? sx0 : ex;
    r.x1 = xlt ? ex : sx0;
    const bool ylt = sy0 < ey;                                            // fcmp s0, s1; b.pl
    r.y0 = ylt ? sy0 : ey;
    r.y1 = ylt ? ey : sy0;
    return r;
}

void pass_sun_shadow_cascade(ShadowTarget* t, PassHolder* holder, int32_t cascade, const uint8_t* record_618,
                             const uint8_t* record_620, uint32_t one) {
    // -- 0x8028fc78..0x8028fcd8: the reallocation
    uint32_t flags = t->flags_750;
    if ((flags & 2u) != 0) {
        const int32_t needed = shadow_target_needed_layers(t);
        const int32_t floor_layers = t->min_layers;
        const int32_t layers = needed > floor_layers ? needed : floor_layers;   // csel gt
        const uint32_t x3 = t->unk_631;
        shadow_target_release(t);
        if (t->unk_3e0 != nullptr) shadow_dta_free(t->unk_3e0);
        t->unk_3e0 = nullptr;
        if (t->unk_4e0 != nullptr) shadow_dta_free(t->unk_4e0);
        t->unk_4e0 = nullptr;
        pass_sun_shadow_alloc(t, holder, layers, x3);
        flags = t->flags_750 & 0xfdu;                                     // ldrb; and #0xfffffffd; strb
        t->flags_750 = uint8_t(flags);
    }

    // -- 0x8028f9c0..0x8028f9e4, 0x8028fcdc..0x8028fd28, 0x8028fd48..0x8028fd5c: the layer and slice
    uint32_t slice;
    const uint32_t per = t->layers_per_slice;
    if ((flags & 4u) != 0 && per != 0) {
        const int32_t q = cascade / int32_t(per);                         // sdiv
        const int32_t layer = cascade - q * int32_t(per);                 // msub
        if (uint32_t(layer) != t->layer) {
            t->dirty |= 2u;
            t->layer = uint16_t(layer);
        }
        slice = t->slice;
        if (uint32_t(q) != t->slice) {
            t->dirty |= 1u;
            t->slice = uint8_t(q);
            slice = uint32_t(q);
        }
    } else {
        if (uint32_t(cascade) != t->layer) {
            t->dirty |= 2u;
            t->layer = uint16_t(cascade);
        }
        slice = t->slice;
        if (slice != 0) {
            t->dirty |= 1u;
            t->slice = 0;
            slice = 0;
        }
    }

    // -- 0x8028f9e8..0x8028faa8: the view size and bounds
    const float inv = 1.0f / float((slice & 0xffu) + 1u);                 // ucvtf; fdiv
    const float w = inv * float(t->width);                                // scvtf; fmul s9
    const float h = inv * float(t->height);                               // fmul s8
    for (uint64_t& q : t->unk_708) q = 0;
    t->unk_748 = shadow_target_address(t, 0x5e0);
    const float max_x = fmaxnm_a64(w, 0.0f);
    const float max_y = fmaxnm_a64(h, 0.0f);
    const float min_x = w > 0.0f ? 0.0f : w;                              // fcsel gt
    const float min_y = h > 0.0f ? 0.0f : h;
    t->view_width = w;
    t->view_height = h;
    t->view_max_x = max_x;
    t->view_max_y = max_y;
    t->view_min_x = min_x;
    t->view_min_y = min_y;

    ShadowViewport vp;
    vp.vtable = shadow_viewport_vtable_base() + 0x10;
    vp.x0 = FLT_MAX; vp.y0 = FLT_MAX;                                     // x 0x7f7fffff7f7fffff
    vp.x1 = -FLT_MAX; vp.y1 = -FLT_MAX;                                   // x 0xff7fffffff7fffff
    vp.rotation = shadow_device_rotation();
    vp.depth_near = 0.0f; vp.depth_far = 1.0f;                            // x 0x3f80000000000000
    const uint32_t rot = uint32_t(vp.rotation);
    if (rot - 1u < 2u) {                                                  // 1, 2: x and y swapped
        vp.x0 = min_y; vp.y0 = min_x; vp.x1 = max_y; vp.y1 = max_x;
    } else if (rot == 0 || rot - 3u <= 2u) {                              // 0, 3..5
        vp.x0 = w > 0.0f ? 0.0f : w;                                      // fcsel gt (again)
        vp.y0 = min_y;
        vp.x1 = w > 0.0f ? w : 0.0f;                                      // fcsel gt: NaN gives 0 here
        vp.y1 = max_y;
    }

    // -- 0x8028fac8..0x8028fae0, 0x8028fb54..0x8028fc74
    shadow_draw_viewport_scissor(vp, holder, t);
    if (t->scissor_enabled == 1) {
        const float offset[2] = {load_f32(record_618, 0), load_f32(record_618, 1)};
        const float scale[2] = {load_f32(record_620, 0), load_f32(record_620, 1)};
        const ScissorRect r = cascade_scissor_rect(w, h, t->scissor_margin, offset, scale);
        ShadowViewport rect;
        rect.vtable = vp.vtable;                                          // x24 + 0x10
        rect.x0 = r.x0; rect.y0 = r.y0; rect.x1 = r.x1; rect.y1 = r.y1;
        rect.rotation = shadow_device_rotation();                         // ldr w8, [x25] (re-read)
        rect.depth_near = 0.0f; rect.depth_far = 1.0f;
        shadow_draw_scissor(rect, holder, t);
    }

    // -- 0x8028fae4..0x8028fb30
    ShadowClearValues clear;
    for (float& v : clear.values) v = 1.0f;
    clear.unk_84 = 0;
    const uint32_t bits = (one & 1u) != 0 ? kCascadeClearFlags : 0u;     // tst w21, #1; csel ne
    shadow_pass_rt_setup(t, holder, vp, bits, bits, clear);
}

}  // namespace hr::port::shadow
