// Verified. sun_shadow_split_update 0x80492370 (whole); see the header.
#include "port/shadow/sun_shadow_split_update.h"

#include <bit>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"

namespace hr::port::shadow {

namespace {

using namespace hr::port::a64;

constexpr float kFovyRatioBase = std::bit_cast<float>(0xbe6c7e70u);    // g_83e609e8 (-0.230951)
constexpr float kFovyRatioScale = std::bit_cast<float>(0x4028f234u);   // g_83e60778 (2.639783)
constexpr float kLowResBase = std::bit_cast<float>(0xbface819u);       // g_83e60340 (-1.350833)
constexpr float kLowResScale = std::bit_cast<float>(0x40a152f7u);      // g_83e6046c (5.041378)
constexpr float kRadToDeg = std::bit_cast<float>(0x42652ee0u);         // g_83e60188 (57.29578)
constexpr float kFltMax = std::bit_cast<float>(0x7f7fffffu);
constexpr float kNegZero = std::bit_cast<float>(0x80000000u);
constexpr int32_t kMatrixCalcTypes[2] = {0, 1};                        // g_83f0f780

template <class T> T ld(const void* base, uint64_t off) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof v);
    return v;
}
template <class T> void st(void* base, uint64_t off, T v) {
    std::memcpy(static_cast<uint8_t*>(base) + off, &v, sizeof v);
}
template <class T> T* at(T* base, int64_t byte_offset) {
    return reinterpret_cast<T*>(reinterpret_cast<uintptr_t>(base) + static_cast<uintptr_t>(byte_offset));
}
uint32_t bits(float f) { return std::bit_cast<uint32_t>(f); }

/// The address of clip plane i: i when the count is above i (cmp w, #i-1 ... csel hi), else entry 0
uint8_t* clip_plane(SplitContext* k, uint32_t i) {
    const uint32_t count = k->clip_plane_count;                         // ldr w, [x24, #0x19d8]
    uint8_t* base = reinterpret_cast<uint8_t*>(k->clip_planes);         // ldr x, [x24, #0x19e0]
    return base + (count > i ? 0x14ull * i : 0);
}

}  // namespace

void sun_shadow_split_update(SunShadowQuality& q, uint32_t view_index, const SplitCamera& camera,
                             const SplitDepthRange* depth_range, const SplitDepthSource& depth_source, SplitB28* b28) {
    SplitContext* const k = q.context;                                  // ldr x24, [x0, #8]
    if (!k) return;                                                     // cbz x24, B53
    const uint32_t w1 = view_index;
    // B1
    const uint32_t view_count = q.view_count;                           // ldr w9, [x0, #0x10]
    SunFocusView* const views = q.views;                                // ldr x10, [x0, #0x18]
    const uint32_t level = q.quality_level;                             // ldrb w8, [x0, #0x21]
    SunFocusView* const v = at(views, static_cast<int64_t>(static_cast<int32_t>(w1 < view_count ? w1 : 0)) << 4);
    {
        const uint8_t b = v->flags;                                     // ldrb w9, [x25, #0xe]
        if (b & 1) v->flags = static_cast<uint8_t>(b & 0xfe);           // B2
    }
    // B3..B5: the flag word
    {
        const uint32_t w10 = q.flags;                                   // ldr w10, [x19, #0x24]
        uint32_t w9 = (w10 & 0x20000) ? ((w10 & 0xfff9ffffu) | 0x40000u) : w10;
        if ((w10 & 0x20000) || !(w9 & 0x2000)) {                        // tbnz w10, #17 / tbnz w9, #13
            w9 = (w9 & 0x2000) == 0 ? (w9 & 0xfffbdfffu) : w9;          // B5
            q.flags = w9;                                               // str w9, [x19, #0x24]
        }
    }
    // B6
    float s0 = fmadd(camera.fovy_param, kFovyRatioScale, kFovyRatioBase);   // fmadd s0, s0, s2, s1
    {
        const float s1 = s0 > 1.0f ? 1.0f : s0;                         // fcsel s1, s1, s0, gt
        s0 = s0 < 0.0f ? 0.0f : s1;                                     // fcsel s0, s2, s1, mi
    }
    const float focus = v->focus;                                       // ldr s1, [x25]
    v->fovy_ratio = s0;                                                 // str s0, [x25, #4]
    uint32_t w11 = q.flags;                                             // ldr w11, [x19, #0x24]
    const float focus_max = q.focus_max;                                // ldr s3, [x19, #0x9c]
    float s10 = camera.near_z;                                          // ldr s10, [x21, #0x1c8]
    const float s9 = camera.far_z;                                      // ldr s9, [x21, #0x1cc]
    const float* const far_start = (w11 & 0x2000) == 0 ? &q.far_end : &q.far_start_half;   // csel x10, x12, x10, eq
    const float s11 = focus < focus_max ? focus : focus_max;            // fcsel s11, s1, s3, mi
    const float far_start_v = *far_start;                               // ldr s0, [x10]
    float s12;
    {
        const float d = fsub(s11, q.focus_base);                        // fsub s1, s11, s1
        s12 = d < 0.0f ? 0.0f : d;                                      // fcsel s12, s2, s1, mi
    }
    float s1;
    {
        const float near_min = q.near_min;                              // ldr s1, [x19, #0xd0]
        s1 = s10 > near_min ? s10 : near_min;                           // fcsel s1, s10, s1, gt
    }
    const bool depth_valid = depth_range && (depth_range->flags & 0x21) == 1;   // B6 cbz x20 / B7
    uint8_t enable = 0;                                                 // w10
    if (depth_valid) {
        enable = static_cast<uint8_t>((w11 >> 2) & 1);                  // ubfx w10, w11, #2, #1
        if (w11 & SplitFlag::kClipPlanes) {                             // B9: the four planes
            const float (*m)[4] = camera.view;
            {   // plane 0: 0x804924b4..0x8049252c
                const float c = q.clip_offset;
                const float d8 = m[0][0], dc = m[0][1], e0 = m[0][2], e4 = m[0][3];
                const float e8 = m[1][0], ec = m[1][1], f0 = m[1][2], f4 = m[1][3];
                const float f8 = m[2][0], fc = m[2][1], c100 = m[2][2];
                const float s4 = fsub(kFltMax, c);
                const float s7 = fadd(e0, dc);
                const float s19 = fadd(f0, ec);
                const float s23 = fadd(c100, fc);
                const float s5 = fmul(s4, 0.0f);
                const float s16 = fmadd(s7, 0.0f, d8);
                float s6 = fmadd(s4, d8, e4);
                const float c104 = m[2][3];
                const float s20 = fmadd(s19, 0.0f, e8);
                const float s24 = fmadd(s23, 0.0f, f8);
                s6 = fmadd(s7, s5, s6);
                float s7b = fmadd(e8, s4, f4);
                float s4b = fmadd(f8, s4, c104);
                s7b = fmadd(s19, s5, s7b);
                s4b = fmadd(s23, s5, s4b);
                float s5b = fmul(s6, s16);
                s5b = fmadd(s7b, s20, s5b);
                s4b = fmadd(s4b, s24, s5b);
                uint8_t* p = reinterpret_cast<uint8_t*>(k->clip_planes);   // ldr x11, [x24, #0x19e0]
                st(p, 0, s16); st(p, 4, s20); st(p, 8, s24); st(p, 0xc, s4b);
            }
            {   // plane 1: 0x80492530..0x804925cc
                const float c = q.clip_offset;
                const float d8 = m[0][0], dc = m[0][1], e0 = m[0][2], e4 = m[0][3];
                const float e8 = m[1][0], ec = m[1][1], f0 = m[1][2], f4 = m[1][3];
                const float f8 = m[2][0], fc = m[2][1];
                uint8_t* p = clip_plane(k, 1);
                const float s5 = fsub(kFltMax, c);
                const float s4 = kNegZero;
                float s17 = fmadd(dc, 0.0f, d8);
                float s16 = fadd(e0, dc);
                float s27 = fmadd(fc, 0.0f, f8);
                float s22 = fmadd(ec, 0.0f, e8);
                float s7 = fmul(d8, s5);
                const float s6 = fmul(s5, s4);
                s17 = fnmsub(e0, s4, s17);
                const float c100 = m[2][2];
                s22 = fnmsub(f0, s4, s22);
                s7 = fnmsub(s16, s6, s7);
                s16 = fadd(f0, ec);
                s27 = fnmsub(c100, s4, s27);
                const float s18 = fadd(c100, fc);
                s7 = fadd(s7, e4);
                const float s19 = fmul(s5, e8);
                float s5b = fmul(s5, f8);
                s16 = fnmsub(s16, s6, s19);
                const float c104 = m[2][3];
                s5b = fnmsub(s18, s6, s5b);
                float s6b = fmul(s7, s17);
                s16 = fadd(s16, f4);
                s5b = fadd(s5b, c104);
                s6b = fmadd(s16, s22, s6b);
                s5b = fmadd(s5b, s27, s6b);
                st(p, 0, s17); st(p, 4, s22); st(p, 8, s27); st(p, 0xc, s5b);
            }
            {   // plane 2: 0x804925d0..0x80492650
                const float c = q.clip_offset;
                const float d8 = m[0][0], dc = m[0][1], e0 = m[0][2], e4 = m[0][3];
                const float e8 = m[1][0], ec = m[1][1], f0 = m[1][2], f4 = m[1][3];
                const float f8 = m[2][0], fc = m[2][1], c100 = m[2][2];
                uint8_t* p = clip_plane(k, 2);
                const float s5 = fsub(kFltMax, c);
                const float s7 = fadd(e0, d8);
                const float s19 = fadd(f0, e8);
                const float s23 = fadd(c100, f8);
                const float s6 = fmul(s5, 0.0f);
                const float s17 = fmadd(s7, 0.0f, dc);
                float s16 = fmadd(dc, s5, e4);
                const float c104 = m[2][3];
                const float s21 = fmadd(s19, 0.0f, ec);
                const float s25 = fmadd(s23, 0.0f, fc);
                const float s7b = fmadd(s7, s6, s16);
                s16 = fmadd(ec, s5, f4);
                float s5b = fmadd(fc, s5, c104);
                s16 = fmadd(s19, s6, s16);
                s5b = fmadd(s23, s6, s5b);
                float s6b = fmul(s7b, s17);
                s6b = fmadd(s16, s21, s6b);
                s5b = fmadd(s5b, s25, s6b);
                st(p, 0, s17); st(p, 4, s21); st(p, 8, s25); st(p, 0xc, s5b);
            }
            {   // plane 3: 0x80492654..0x804926ec
                const float c = q.clip_offset;
                const float d8 = m[0][0], dc = m[0][1], e8 = m[1][0], ec = m[1][1], f8 = m[2][0], fc = m[2][1];
                const float e0 = m[0][2], e4 = m[0][3], f0 = m[1][2], f4 = m[1][3], c100 = m[2][2];
                uint8_t* p = clip_plane(k, 3);
                const float s4 = kNegZero;
                const float s3 = fsub(kFltMax, c);
                float s16 = fmadd(d8, 0.0f, dc);
                float s21 = fmadd(e8, 0.0f, ec);
                float s2 = fmadd(f8, 0.0f, fc);
                const float s5 = fmul(s3, s4);
                s16 = fnmsub(e0, s4, s16);
                s21 = fnmsub(f0, s4, s21);
                s2 = fnmsub(c100, s4, s2);
                float s4b = fadd(e0, d8);
                float s6 = fmul(s3, dc);
                const float s7 = fmul(s3, ec);
                float s3b = fmul(s3, fc);
                const float s17 = fadd(c100, f8);
                s4b = fnmsub(s4b, s5, s6);
                s6 = fadd(f0, e8);
                s3b = fnmsub(s17, s5, s3b);
                s6 = fnmsub(s6, s5, s7);
                const float c104 = m[2][3];
                s4b = fadd(s4b, e4);
                s4b = fmul(s4b, s16);
                s6 = fadd(s6, f4);
                s3b = fadd(s3b, c104);
                s4b = fmadd(s6, s21, s4b);
                s3b = fmadd(s3b, s2, s4b);
                st(p, 0, s16); st(p, 4, s21); st(p, 8, s2); st(p, 0xc, s3b);
            }
            w11 = q.flags;                                              // ldr w11, [x19, #0x24]
        }
        if (w11 & SplitFlag::kDepthNear) {                              // B11
            const float r = depth_range->depth_max;                     // ldr s2, [x20, #0x6a0]
            const float d = depth_source.depth;                         // ldr s1, [x4, x11]
            s10 = d < r ? d : r;                                        // fcsel s10, s1, s2, mi
            s1 = fsub(s10, q.depth_near_offset);                        // fsub s1, s10, s1
        }
    }
    // B13: the enable bytes (planes 0..3 the condition, 3..5 zero)
    const uint8_t* const level_row = reinterpret_cast<const uint8_t*>(&q) + static_cast<uint64_t>(level) * 6;   // umaddl
    st(k->clip_planes, 0x10, enable);
    st(clip_plane(k, 1), 0x10, enable);
    st(clip_plane(k, 2), 0x10, enable);
    st(clip_plane(k, 3), 0x10, enable);
    st(clip_plane(k, 3), 0x10, uint8_t{0});
    st(clip_plane(k, 4), 0x10, uint8_t{0});
    st(clip_plane(k, 5), 0x10, uint8_t{0});

    float split[4];                                                     // x29 - 0x40
    const float near_max = q.near_max;                                  // ldr s2, [x19, #0xd4]
    const uint32_t w12 = q.flags;                                       // ldr w12, [x19, #0x24]
    const uint32_t count_base = static_cast<uint32_t>(q.cascade_count);   // ldr w10, [x19, #0xe8]
    split[0] = near_max < s1 ? near_max : s1;                           // fcsel s1, s2, s1, mi
    const float offset_scale = q.focus_offset_scale, offset = q.focus_offset;   // ldp s2, s3, [x19, #0xa4]
    const float off = (w12 & 0x2000) == 0 ? offset : 0.5f;              // fcsel s3, s3, s4, eq
    const float ratio = v->fovy_ratio;                                  // ldr s4, [x25, #4]
    split[1] = fmadd(off, offset_scale, s11);                           // fmadd s2, s3, s2, s11
    const float far_end = q.far_end;                                    // ldr s3, [x19, #0xb4]
    float far;
    uint32_t n;                                                         // w22
    {
        const float s5 = fsub(far_end, far_start_v);
        const float lerped = fmadd(s5, ratio, far_start_v);             // fmadd s0, s5, s4, s0
        const float min_offset = q.far_min_offset, margin = q.far_margin;   // ldp s5, s4, [x19, #0xbc]
        q.far_lerped = lerped;                                          // str s0, [x19, #0xb0]
        const float a = fsub(lerped, margin);
        const float lo = fadd(min_offset, split[1]);
        const float s6 = fadd(a, s12);
        float f = s6 < s9 ? s6 : s9;                                    // fcsel s0, s6, s9, mi
        f = lo > f ? lo : f;                                            // fcsel s0, s5, s0, gt
        far = fadd(f, margin);
        const float mid = q.mid_split;                                  // ldr s4, [x19, #0xdc]
        const float span = fsub(far, split[1]);
        uint32_t drop = far < s6 ? 1u : 0u;                             // cset w9, mi
        split[2] = fmadd(span, mid, split[1]);
        drop &= w12 >> 5;                                               // and w9, w9, w12, lsr #5
        n = count_base - drop;                                          // sub w22, w10, w9: the cascade count
        split[3] = far;
        q.far_max = far > far_end ? far : far_end;                      // fcsel s2, s0, s3, gt; str s2, [x19, #0xc8]
    }

    // B13 bics / B14..B25: the layout (w13), the forced bit (w11), the map size row (w9, w10) and its ratio (s2)
    uint32_t lo_size, hi_size, forced, layout;
    float t;
    if ((0x42000u & ~w12) == 0) {                                       // B14
        lo_size = ld<uint16_t>(level_row, 0x7c);                        // ldurh w9, [x11, #0x7c]
        const float r = fmadd(camera.fovy_param, kLowResScale, kLowResBase);   // fmadd s2, s2, s4, s3
        const float c = r > 1.0f ? 1.0f : r;
        t = r < 0.0f ? 0.0f : c;                                        // fcsel s2, s2 (0), s3, mi
        hi_size = lo_size;                                              // B16 / B23: mov w10, w9
        if ((w12 & SplitFlag::kForce2Level) && level != 2) forced = 4, layout = 2;   // B16
        else forced = 0, layout = n;                                    // B24
    } else {                                                            // B17
        lo_size = ld<uint16_t>(level_row, 0x7a);                        // ldurh w9, [x11, #0x7a]
        hi_size = ld<uint16_t>(level_row, 0x78);                        // ldurh w10, [x11, #0x78]
        t = 1.0f;
        if (w12 & SplitFlag::kForce2) forced = 4, layout = 2;           // B25
        else if ((w12 & SplitFlag::kForce2Soft) && ((v->flags & 2) || q.softness >= 0.5f)) forced = 4, layout = 2;
        else if (w12 & SplitFlag::kForce3) forced = 4, layout = 3;      // B22
        else forced = 0, layout = n;                                    // B24
    }
    // B26
    v->layout = static_cast<uint8_t>(layout);                           // strb w13, [x25, #0xc]
    v->layout_copy = static_cast<uint8_t>(layout);                      // strb w13, [x25, #0xd]
    const uint32_t shadow_count = k->shadow_count;                      // ldr w12, [x24, #0xd58]
    SplitSunShadow* const f =
        at(k->shadows, static_cast<int64_t>(static_cast<int32_t>(w1 < shadow_count ? w1 : 0)) * 0x15d0);   // smaddl
    {
        const uint8_t fl = f->target_flags;                             // ldrb w12, [x26, #0xae8]
        f->layers_per_slice = static_cast<uint8_t>(layout);             // strb w13, [x26, #0xaea]
        f->target_flags = static_cast<uint8_t>((fl & 0xfbu) | forced);  // strb w11, [x26, #0xae8]
    }
    if (b28) {                                                          // B27
        const uint32_t count = b28->record_count;                       // ldr w13, [x5, #0x220]
        SplitB28Record* const records = b28->records;                   // ldr x14, [x5, #0x228]
        const uint8_t a = v->layout, b = v->layout_copy;                // ldrb w11 / w12
        SplitB28Record* const r =
            at(records, static_cast<int64_t>(static_cast<int32_t>(w1 < count ? w1 : 0)) * 0x790);   // smaddl
        r->layout = a;                                                  // str w11, [x13, #0x1d0]
        r->layout_copy = b;                                             // str w12, [x13, #0x1cc]
    }
    // B28..B30: the map size
    const float lo_f = static_cast<float>(lo_size);                     // ucvtf s3, w9
    const int32_t diff = static_cast<int32_t>(hi_size - lo_size);       // sub w9, w10, w9
    const uint8_t b26 = ld<uint8_t>(&q, 0x26);                          // ldrb w10, [x19, #0x26]
    double reso_scale = 1.0;                                            // fmov d8, #1.0
    int32_t size = fcvtzs_w(fmadd(t, scvtf_s(diff), lo_f));             // fmadd s2, s2, s4, s3; fcvtzs w9, s2
    if ((b26 & 0x80) && level != 2) {                                   // B30
        const float sr = v->shadow_ratio;                               // ldr s2, [x25, #8]
        const float scale_min = q.reso_scale_min, r0 = q.reso_ratio_start;   // ldp s4, s3, [x19, #0xfc]
        const float r1 = q.reso_ratio_end;                              // ldr s5, [x19, #0x104]
        const float a = fsub(sr, r0);
        const float b = fsub(r1, r0);
        const float x = fdiv(a, b);
        const float c = x > 1.0f ? 1.0f : x;                            // fcsel s5, s3, s2, gt
        const float xc = x < 0.0f ? 0.0f : c;                           // fcsel s2, s2 (0), s5, mi
        const float m1 = fadd(scale_min, -1.0f);                        // fadd s4, s4, s5
        const float scale = fmadd(xc, m1, 1.0f);                        // fmadd s2, s2, s4, s3
        const float sz = fmul(scale, scvtf_s(size));                    // fmul s3, s2, s3
        reso_scale = fcvt_d(scale);                                     // fcvt d8, s2
        size = fcvtzs_w(sz);                                            // fcvtzs w9, s3
    }
    // B31
    const uint32_t size8 = (static_cast<uint32_t>(size) + 7) & 0xfffffff8u;   // w23
    {
        const uint64_t x8 = static_cast<uint64_t>(size8) >> 3;
        uint64_t x9 = size8;
        x9 = (x9 & ~(0x1fffffffull << 35)) | ((x8 & 0x1fffffffull) << 35);   // bfi x9, x8, #35, #29
        q.map_size_out = x9;                                            // str x9, [x19, #0xe0]
    }
    f->map_width = static_cast<int32_t>(size8);                         // str w23, [x26, #0x408]
    const uint32_t e4 = ld<uint32_t>(&q, 0xe4);                         // ldr w8, [x19, #0xe4]
    f->cascade_count_508 = static_cast<int32_t>(n);                     // str w22, [x26, #0x508]
    f->map_height = static_cast<int32_t>((e4 + 7) & 0xfffffff8u);       // str w8, [x26, #0x428]
    int32_t last;
    {
        const int32_t rc = static_cast<int32_t>(f->record_count);       // ldr w8, [x26, #0x388]
        int32_t c = static_cast<int32_t>(n) < rc ? static_cast<int32_t>(n) : rc;   // csel lt
        c = c > 1 ? c : 1;                                              // csinc gt
        f->cascade_count = c;                                           // str w8, [x26, #0x250]
        last = c;
    }
    if (static_cast<int32_t>(n) >= 1) {                                 // b.lt B36
        const float lim_start = q.skip_limit_start, lim_end = q.skip_limit_end;   // ldp s3, s2, [x19, #0xf4]
        float* const splits = f->splits;                                // ldr x8, [x26, #0x330]
        const float screen = q.screen;                                  // ldr s4, [x19, #0xf0]
        const float d = fsub(lim_end, lim_start);
        st(splits, 0, bits(split[0]));                                  // str s1, [x8]
        const uint32_t margin0 = ld<uint32_t>(&q, 0x30);                // ldr s1, [x19, #0x30]
        uint32_t* const margins = f->margins;                           // ldr x8, [x26, #0x378]
        const float limit = fmadd(d, screen, lim_start);                // fmadd s2, s2, s4, s3
        st(margins, 0, margin0);                                        // str s1, [x8]
        st(k, 0xd88, limit);                                            // str s2, [x24, #0xd88]
        {
            const uint32_t fl = q.flags;                                // ldr w8, [x19, #0x24]
            SplitCascadeRecord* const records = f->records;             // ldr x10, [x26, #0x390]
            records->matrix_calc_type = kMatrixCalcTypes[(fl & 0x80) == 0 ? 1 : 0];   // str w9, [x10, #0x70]
        }
        if (n != 1) {                                                   // B33 / B34
            uint64_t i = 1;
            do {
                // the stack array (x29 - 0x40) holds 4 splits. n <= 3 in the game: Q+0xe8 is 3
                // (sun_shadow_quality_ctor 0x80dddae8) or this function's 1 / 3 (0x80492b24); a scan of the image's
                // stores to +0xe8 in the code that loads [scene+0xb30] finds no other writer. i >= 4 would read the
                // frame's saved d12 and the pad above it: not modelled (0.0f is not the engine's value)
                const float s = i < 4 ? split[i] : 0.0f;                // ldr s1, [x12, x11, lsl #2]
                st(f->splits, i * 4, bits(s));                          // str s1, [x14, x11, lsl #2]
                const uint32_t m = ld<uint32_t>(&q, 0x44 + 0x14 * (i - 1));   // ldr s1, [x10], #0x14
                st(f->margins, i * 4, m);                               // str s1, [x14, x11, lsl #2]
                st(k, 0xd90 + 8 * (i - 1), limit);                      // str s2, [x9], #8
                const uint32_t fl = q.flags;                            // ldr w14, [x19, #0x24]
                const uint32_t rc = f->record_count;                    // ldr w15, [x26, #0x388]
                SplitCascadeRecord* const records = f->records;         // ldr x16, [x26, #0x390]
                const int32_t type = kMatrixCalcTypes[(fl & 0x40) == 0 ? 1 : 0];
                const uint64_t idx = i < rc ? i : 0;                    // cmp x11, x15; csel lo
                i++;
                at(records, static_cast<int64_t>(idx * 0x628))->matrix_calc_type = type;   // madd; str w14, [x15, #0x70]
            } while (static_cast<uint64_t>(n) != i);                    // cmp x22, x11
        }
        last = f->cascade_count;                                        // B35: ldr w8, [x26, #0x250]
    }
    st(f->splits, static_cast<uint64_t>(static_cast<int64_t>(last) * 4), bits(far));   // str s0, [x9, w8, sxtw #2]
    uint32_t e8;
    if (q.view_update == 1) {                                           // B37
        split_target_refresh(f->target);                                // bl f_80494020 (x26 + 0x398)
        e8 = 1;
    } else {
        e8 = 3;                                                         // B38
    }
    q.cascade_count = static_cast<int32_t>(e8);                         // str w8, [x19, #0xe8]
    if (w1 != 0) return;                                                // cbnz w1, B53
    if (!(q.flags & SplitFlag::kDebugPrint)) return;                    // B40

    // B41..B52: the debug prints
    {
        double d[8] = {};
        d[0] = fcvt_d(camera.near_z);                                   // ldr s0, [x21, #0x1c8]
        d[5] = fcvt_d(q.softness);
        d[6] = fcvt_d(v->shadow_ratio);
        d[1] = fcvt_d(s10);
        d[2] = fcvt_d(s9);
        d[3] = fcvt_d(s11);
        d[4] = fcvt_d(s12);
        split_debug_print(SplitPrint::kInput, 0, 0, d);
    }
    {
        double d[8] = {};
        const float fovy = fmul(camera.fovy, kRadToDeg);                // fmul s0, s0, s1
        d[1] = fcvt_d(v->fovy_ratio);
        d[3] = fcvt_d(q.screen);
        d[2] = reso_scale;
        d[0] = fcvt_d(fovy);
        split_debug_print(SplitPrint::kFovy, static_cast<int32_t>(size8), 0, d);
    }
    {
        double d[8] = {};
        d[5] = 1.0;
        d[4] = 1.0;
        const float* const splits = f->splits;                          // ldr x8, [x26, #0x330]
        const float a0 = splits[0], a1 = splits[1];                     // ldp s0, s1, [x8]
        if (!(a0 == 0.0f)) d[4] = fcvt_d(fabs_(fdiv(camera.screen_scale, a0)));   // b.eq B43
        const float a2 = splits[2];                                     // ldr s2, [x8, #8]
        const int64_t li = f->cascade_count;                            // ldrsw x9, [x26, #0x250]
        if (!(a1 == 0.0f)) d[5] = fcvt_d(fabs_(fdiv(camera.screen_scale, a1)));
        const float a3 = ld<float>(splits, static_cast<uint64_t>(li * 4));   // ldr s3, [x8, x9, lsl #2]
        d[7] = 1.0;
        d[6] = 1.0;
        if (!(a2 == 0.0f)) d[6] = fcvt_d(fabs_(fdiv(camera.screen_scale, a2)));
        if (!(a3 == 0.0f)) d[7] = fcvt_d(fabs_(fdiv(camera.screen_scale, a3)));
        const uint32_t valid = depth_range && (depth_range->flags & 0x21) == 1 ? 1 : 0;   // B49 / B50
        d[0] = fcvt_d(a0);
        d[1] = fcvt_d(a1);
        d[2] = fcvt_d(a2);
        d[3] = fcvt_d(a3);
        split_debug_print(SplitPrint::kCascade, static_cast<int32_t>(n), valid, d);
    }
    if (ld<uint8_t>(&q, 0x24) & 4) {                                    // ldrb w8, [x19, #0x24]; tbz w8, #2
        for (uint32_t i = 0; i < 4; i++) {
            const uint8_t* p = i == 0 ? reinterpret_cast<const uint8_t*>(k->clip_planes) : clip_plane(k, i);
            double d[8] = {};
            for (int j = 0; j < 4; j++) d[j] = fcvt_d(ld<float>(p, 4 * j));   // ldp s0, s1 / s2, s3
            split_debug_print(SplitPrint::kPlane, static_cast<int32_t>(i), 0, d);
        }
    }
}

}  // namespace hr::port::shadow
