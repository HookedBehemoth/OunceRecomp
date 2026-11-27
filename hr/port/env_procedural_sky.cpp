#include "port/env_procedural_sky.h"

#include <cmath>
#include <initializer_list>

#include "port/a64.h"
#include "port/env_hooks.h"

namespace hr::port {

namespace {
const float kLenFloor = f32_from_bits(0x29cccccdu);   // g_83e604ac (9.0949e-14), C: 0x80494808
const float kInfScale = f32_from_bits(0x1f13cd3bu);   // g_83e60ccc (3.1298e-20), C: 0x80495c34
const float kFogMax = f32_from_bits(0x3f7fffecu);     // g_83e61200 (0.9999988), C: 0x80494b70

inline float clamp0_mi(float x) { return x < 0.0f ? 0.0f : x; }  // fcmp x, #0; fcsel zero, x, mi (NaN kept)

/// fmaxnm s (FPMaxNum): a quiet NaN against a non-quiet-NaN operand becomes -inf, then fmax (a signalling NaN
/// still propagates, quieted); max(+0, -0) = +0
inline bool is_qnan(float v) { return std::isnan(v) && (f32_bits(v) & 0x400000u); }
inline float fmaxnm_a64(float a, float b) {
    const bool qa = is_qnan(a), qb = is_qnan(b);
    if (qa && !qb) a = -INFINITY;
    else if (qb && !qa) b = -INFINITY;
    return fmax_a64(a, b);
}

const EnvCamera* camera_record(const EnvView& view) {
    return view.q18 + view.u8(0x54e0);  // umaddl x2, w8(b[view+0x54e0]), 0x480, [view+0x18] (C: 0x80494a28)
}
}  // namespace

uint32_t env_procedural_sky_copy(EnvScene& scene, EnvView& view, uint32_t idx) {
    EnvSky* s = scene.q0c98;                                       // 0x804947dc
    uint32_t bc0 = s->w(0xbc0);
    if (!(bc0 & 4)) return bc0;                                    // tbz w9, #2 → 0x80494a38
    EnvSky* d = scene.q0ca0;                                       // 0x804947f4

    // the sun direction, normalised (0x804947e8..0x8049484c)
    float x = s->f(0x6c0);
    float len = std::fma(s->f(0x6c4), s->f(0x6c4), x * x);
    len = std::fma(s->f(0x6c8), s->f(0x6c8), len);
    len = std::sqrt(len);
    if (len <= kLenFloor) {                                        // b.ls 0x80495a74 (NaN goes on)
        d->setq(0x6c0, 0);
        d->setw(0x6c8, 0);
    } else if (len == INFINITY) {                                  // 0x80495c2c
        float x0 = x * kInfScale;
        d->setf(0x6c0, x0);
        float y0 = s->f(0x6c4) * kInfScale;
        d->setf(0x6c4, y0);
        float z0 = s->f(0x6c8) * kInfScale;
        float l2 = std::fma(z0, z0, std::fma(y0, y0, x0 * x0));
        l2 = 1.0f / std::sqrt(l2);
        d->setf(0x6c0, l2 * x0);
        d->setf(0x6c4, l2 * y0);
        d->setf(0x6c8, l2 * z0);                                   // 0x80495c78 → 0x8049484c
    } else {
        float inv = 1.0f / len;
        d->setf(0x6c0, inv * x);
        d->setf(0x6c4, s->f(0x6c4) * inv);
        d->setf(0x6c8, s->f(0x6c8) * inv);
    }

    // 0x80494850..0x80494890
    {
        float a = s->f(0x6f0), b = s->f(0x6f4), c = s->f(0x6f8);
        float k = s->f(0x718), w = s->f(0x6fc);
        float r0 = k * a, r1 = k * b, r2 = k * c;
        d->setw(0x6fc, 0x3f800000u);
        d->setf(0x718, w);
        d->setf(0x6f0, r0);
        d->setf(0x6f4, r1);
        d->setf(0x6f8, r2);
    }
    // 16-byte copies (0x80494894..0x80494900): each loads +0 / +8 then stores +8 then +0
    for (uint32_t o : {0x760u, 0x788u, 0x7b0u, 0x7d8u, 0x800u, 0x828u, 0x850u}) {
        uint64_t lo = s->q(o), hi = s->q(o + 8);
        d->setq(o + 8, hi);
        d->setq(o, lo);
    }
    d->setf(0xab0, s->f(0xab0));
    d->setf(0xad0, s->f(0xad0));
    d->setf(0xaf0, s->f(0xaf0));
    d->setf(0x860, s->f(0x860));
    {
        float s2 = s->f(0x8c0), s4 = s->f(0x8e0), s5 = s->f(0x900);
        float s0 = s->f(0x880), s1 = s->f(0x8a0);
        d->setf(0x880, s0);
        d->setf(0x8a0, s1);
        d->setf(0x8c0, clamp0_mi(s2));
        d->setf(0x8e0, clamp0_mi(s4));
        d->setf(0x900, clamp0_mi(s5));
    }
    {
        float s5 = s->f(0x960), s6 = s->f(0x980);
        float s16 = scene.f(0xdb0), s17 = scene.f(0xdbc);
        float s1 = s->f(0x9cc), s0 = s->f(0x9c8), s2 = s->f(0x920), s4 = s->f(0x940);
        uint64_t q9c0 = s->q(0x9c0);
        s16 = s16 * s17;                                           // 0x8049498c
        s5 = clamp0_mi(s5);
        s1 = s16 * s1;                                             // 0x80494998
        s6 = s6 < 0.5f ? 0.5f : s6;                                // fcsel s6, s7(0.5), s6, mi
        float s7 = s->f(0x9a0);
        d->setq(0x9c0, q9c0);
        d->setf(0x9c8, s0);
        d->setf(0x920, s2);
        d->setf(0x940, s4);
        d->setf(0x960, s5);
        d->setf(0x9cc, s1);
        d->setf(0x980, s6);
        d->setf(0x9a0, clamp0_mi(s7));
    }
    {
        float s0 = s->f(0x678), s1 = s->f(0x6b8), s2 = s->f(0x698);
        s0 = clamp0_mi(s0);
        s1 = clamp0_mi(s1);
        float s4 = s2 > 1.0f ? 1.0f : s2;                          // fcsel s4, s4(1), s2, gt
        d->setf(0x678, s0);
        d->setf(0x6b8, s1);
        s2 = s2 < 0.0f ? 0.0f : s4;                                // fcsel s2, zero, s4, mi (on the old s2)
        s0 = s2 < 0.0f ? 0.0f : s2;
        d->setf(0x698, s0);
    }
    const EnvCamera* cam = view.q18;                               // x23 = [view+0x18]
    hook_sky_atmosphere_update(scene.q0ca0, idx, camera_record(view), cam->f(0x228), cam->f(0x22c));  // 0x80494a2c
    return scene.q0c98->w(0xbc0);                                  // 0x80494a30
}

void env_procedural_sky_fog(EnvScene& scene, EnvView& view, EnvItem& it, uint32_t idx, uint32_t bc0) {
    const EnvSky* s = scene.q0c98;
    const bool on = (0x44u & ~bc0) == 0 && s->q528[0] == 1 && s->q528[2] == 1;  // 0x80494a50..0x80494a74
    if (on) {
        const uint8_t* f = s->q528;
        float s0 = s->f(0x8c0);
        float s4 = s->f(0x880), s5 = s->f(0x8a0);
        float s21 = s->f(0x960), s22 = s->f(0x980);
        s5 = s5 - s4;                                              // 0x80494a9c
        float s18;
        std::memcpy(&s18, f + 0xb74, 4);
        float s1 = s->f(0x9c4), s2 = s->f(0x9c8), s3 = s->f(0x9cc);
        float s19 = s->f(0x920), s20 = s->f(0x940);
        float s7 = clamp0_mi(s0);                                  // 8c0
        float s16 = clamp0_mi(s->f(0x8e0));
        s5 = 1.0f / s5;                                            // 0x80494ac0
        float s17 = clamp0_mi(s->f(0x900));
        s4 = s5 * s4;                                              // 0x80494ad0
        float q9c0 = s->f(0x9c0);
        s21 = clamp0_mi(s21);
        s22 = s22 < 0.5f ? 0.5f : s22;
        float s23 = s->f(0x9a0);
        it.setf(0x600, s5);
        it.setf(0x604, s4);
        it.setf(0x608, scene.q0c98->f(0x860));                     // reloaded (0x80494afc)
        s23 = clamp0_mi(s23);
        it.setf(0x614, s17);
        it.setf(0x618, s7);
        it.setf(0x61c, s18);
        it.setf(0x60c, scene.f(0xde8));
        const float eps = f32_from_bits(0x35a00000u);              // 1.1920929e-06
        it.setf(0x610, fmaxnm_a64(s16, eps));
        float r = 1.0f / (s20 - s19);                              // 0x80494b34
        it.setf(0x620, r);
        it.setf(0x624, r * s19);
        it.setw(0x62c, 0x3f800000u);
        it.setf(0x628, (scene.w(0xe34) & 0x20000) == 0 ? 1.0f : 0.0f);  // fcsel s24, s6, eq
        it.setf(0x638, fmaxnm_a64(s22, eps));
        it.setf(0x630, fmaxnm_a64(s21, eps));
        float m = s23 > kFogMax ? kFogMax : s23;                   // 0x80494b78
        it.setf(0x63c, 1.0f - m);
        it.setf(0x640, q9c0);
        it.setf(0x644, s1);
        it.setf(0x648, s2);
        it.setf(0x64c, s3);
    } else {                                                       // 0x80495a80
        it.setq(0x608, 0);
        it.setq(0x618, 0);
        it.setq(0x628, 0);
        it.setq(0x5f0, 0);
        it.setq(0x5f8, 0);
        it.setq(0x600, 0x3851b7183a03126full);                     // 0x600 = 5e-4, 0x604 = 5e-5
        it.setq(0x610, 0x3f8000003f800000ull);
        it.setq(0x620, 0x3f800000ull);                             // 0x620 = 1, 0x624 = 0
        it.setq(0x630, 0x3f800000ull);                             // 0x630 = 1, 0x634 = 0
        it.setw(0x638, 0x3f800000u);
        it.setf(0x63c, 0.0f);                                      // 0x80494b84 with s4 = 0
        it.setf(0x640, 1.0f);
        it.setf(0x644, 0.0f);
        it.setf(0x648, 1.0f);
        it.setf(0x64c, 0.0f);
    }
    const EnvCamera* cam = view.q18;                               // 0x80494ba0..0x80494bb8
    hook_sky_atmosphere_update(scene.q0c98, idx, view.q18 + view.u8(0x54e0), cam->f(0x228), cam->f(0x22c));
}

}  // namespace hr::port
