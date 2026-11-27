// Verified against 0x8009fa10 .. 0x8009fffc, 0x800a2740 .. 0x800a2750, 0x800a2ba4 .. 0x800a2ba8, 0x800a2c3c .. 0x800a2c44, 0x800a2cb0 .. 0x800a2d90, 0x800a2f28 .. 0x800a2f2c, 0x800a2f68 .. 0x800a3284 (F's blocks), 0x800a34c4 .. 0x800a34c8, 0x800a3714 .. 0x800a3734, 0x800a3c6c .. 0x800a3c80 by line on 2026-11-27: 0 deviations fixed
// cull_cpu_shapes's region F, the model manager's shadow-list submit (header: hr/port/ccs_model80.h). Addresses are
// the inlined copy's in cull_cpu_shapes (work/re-scratch/p2/ccs.s).
#include "port/ccs_model80.h"

#include <cmath>

#include "port/a64.h"
#include "port/lds_casters_add.h"
#include "port/scene_b08_shapes_add.h"

namespace hr::port {

namespace {

/// sdiv w: toward zero; a zero divisor gives 0, INT_MIN / -1 gives INT_MIN
int32_t sdiv_w(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return INT32_MIN;
    return a / b;
}

/// fminv s, v.4s: min(min(v0, v1), min(v2, v3)), NaN-propagating
float fminv4(const float v[4]) { return fmin_a64(fmin_a64(v[0], v[1]), fmin_a64(v[2], v[3])); }

/// The light's box against a plane: the corner nearest the plane's back (n < 0: the maximum, else the minimum),
/// n·c + d as fmul / fmla / fmla / fadd (0x8009ff24..0x8009ff48, one lane)
float plane_box(const float n[4], const CcsLight& l) {
    const float cx = n[0] < 0.0f ? l.f68c[0] : l.f680[0];               // fcmlt; bsl v1, v19, v16
    const float cy = n[1] < 0.0f ? l.f68c[1] : l.f680[1];               // bsl v4, v20, v17
    const float cz = n[2] < 0.0f ? l.f68c[2] : l.f680[2];               // bsl v6, v21, v18
    float d = n[0] * cx;                                                // fmul v1, v22, v1
    d = std::fma(cy, n[1], d);                                          // fmla v1, v4, v23
    d = std::fma(cz, n[2], d);                                          // fmla v1, v6, v24
    return n[3] + d;                                                    // fadd v1, v25, v1
}

/// The L+0x5f8 sign bits from P+0x2c when P+0x8a bit 0 (0x800a314c..0x800a3284, the count == 0 path; and the
/// count > 0 path's 0x800a30b8..0x800a3238 with its own exit for 0 / NaN). Returns false on the 0 / NaN exit
/// (0x800a3154 -> 0x8009ffbc with w23 = 0).
bool light_sign_bits(const CcsModelParam& p, CcsLight& l) {
    if (!(p.w88 >> 16 & 1)) {                                           // b[P+0x8a] bit 0 clear
        l.w5f8 &= ~0x20u;                                               // ldclr 0x20
        l.w5f8 &= ~0x40u;                                               // ldclr 0x40
        return true;
    }
    const float f = p.f2c;
    if (f > 0.0f) {                                                     // fcmp; b.le not taken
        l.w5f8 |= 0x20u;                                                // ldset 0x20
        l.w5f8 &= ~0x40u;                                               // ldclr 0x40
        return true;
    }
    if (f < 0.0f) {                                                     // b.pl not taken (N set)
        l.w5f8 &= ~0x20u;                                               // ldclr 0x20
        l.w5f8 |= 0x40u;                                                // ldset 0x40
        return true;
    }
    l.w5f8 &= ~0x20u;                                                   // 0x800a3154: 0 or NaN
    l.w5f8 &= ~0x40u;
    return false;
}

/// 0x8009fe20..0x8009ffb8 and 0x800a2f68..0x800a3284: the local light's lists. Returns w23 at 0x8009ffbc / 0x8009ffb8.
uint32_t light_submit(const CcsM80Model& model, CcsLds& sb, CcsModelParam& p, const CcsModel80Env& env) {
    const int32_t li = p.w28;                                           // 0x8009fe24 (x23 = [[model+0x78]+0x18])
    if (li == -1) return 0;                                             // cmn; b.eq -> 0x8009ffb8
    const int32_t si = (uint32_t)li < sb.wa88 ? li : 0;                // 0x8009fe3c cmp; b.hs -> 0x800a3208
    const CcsLdsLightSlot* slot = &sb.qa90[si];                         // 0x8009fe44 sxtw; lsl #5 (x26)
    CcsLight* lp = slot->q10;                                           // 0x8009fe4c (x25)
    if (!lp) return 0;                                                  // cbz -> 0x8009ffb8
    CcsLight& l = *lp;
    const int32_t d = env.g_83ca34e0[sb.wc60];                          // 0x8009fe54..0x8009fe60 (ldrsw index)
    const int32_t q = sdiv_w(li, d);                                    // 0x8009fe64 sdiv (w28)
    const int32_t lj = (uint32_t)q < sb.wb10 ? q : 0;                  // 0x8009fe70 cmp; b.hs -> 0x800a3254 (w14)
    CcsLdsLightList* lists = sb.qb18;                                   // 0x8009fe78 (x13)
    if (!(l.w5f8 >> 1 & 1)) return 0;                                   // 0x8009fe80 tbz #1
    if (l.w5f8 >> 4 & 1) return 0;                                      // 0x8009fe88 tbnz #4
    if (l.w5f8 >> 9 & 1) return 0;                                      // 0x8009fe90 tbnz #9

    const CcsLdsCamera& cam = *sb.qb00;                                 // 0x8009fe94
    {   // 0x8009fe98..0x8009fec8: the camera's maximum minus the light's minimum, lane 3 = 0
        const float v[4] = {cam.f25c[0] - l.f680[0], cam.f25c[1] - l.f680[1], cam.f25c[2] - l.f680[2], 0.0f};
        if (fminv4(v) < 0.0f) return 0;                                 // fminv; fcmp #0; b.mi
    }
    {   // 0x8009fecc..0x8009ff0c: the light's maximum minus the camera's minimum, lane 3 = 0
        const float v[4] = {l.f68c[0] - cam.f250[0], l.f68c[1] - cam.f250[1], l.f68c[2] - cam.f250[2], 0.0f};
        if (fminv4(v) < 0.0f) return 0;
    }
    {   // 0x8009ff10..0x8009ff54: the four planes at +0x1f0 (ld4: lane i = plane i)
        const float v[4] = {plane_box(cam.f1f0[0], l), plane_box(cam.f1f0[1], l), plane_box(cam.f1f0[2], l),
                            plane_box(cam.f1f0[3], l)};
        if (fmaxv4(v) > 0.0f) return 0;                                 // fmaxv; fcmp #0; b.gt
    }
    {   // 0x8009ff58..0x8009ff94: the two planes at +0x230 (ld4 .2s)
        const float a = plane_box(cam.f230[0], l), b = plane_box(cam.f230[1], l);
        if (fmax_a64(a, b) > 0.0f) return 0;                            // fmaxp s1, v1.2s; b.gt
    }
    // 0x8009ff98..0x8009ffa8: s0..s5 = the light's min x, y, z (v0 lanes 0, 1; s2), max x, y, z (v3 lanes 0, 1; s5)
    if (!(hook_occluder_aabb_test(*sb.qb08, l.f680[0], l.f680[1], l.f680[2], l.f68c[0], l.f68c[1], l.f68c[2]) & 1))
        return 0;                                                       // tbz w0, #0
    if (l.f7c0 == 0.0f) return 0;                                       // 0x8009ffb0 fcmp; b.ne (NaN goes on)
    if (l.f7c8 == 0.0f) return 0;                                       // 0x800a2f6c fcmp; b.eq

    const uint32_t n = model.h24;                                       // 0x800a2f74
    if (n == 0) {                                                       // cbz -> 0x800a3148
        light_sign_bits(p, l);                                          // (both exits give w23 = 0)
        return 0;
    }
    const uint32_t sub = (uint32_t)li - (uint32_t)d * (uint32_t)q;     // 0x800a2f9c msub w10, w10, w28, w27
    const uint32_t lod = (uint32_t)(model.q40->b64 & 0xf) << 6;         // 0x800a2fa8..0x800a2fb0 (sp+0x150)
    CcsLdsLightList& entry = lists[lj];                                 // 0x800a2fb8..0x800a2fc0 (sp+0x178)
    bool any = false;                                                   // sp+0x160
    for (uint32_t k = 0; k != n; k++) {
        const CcsM80Shape* shape = hook_model_shape_get(model, model.q30[k]);   // 0x800a2fc4..0x800a2fdc blr
        const CcsMaterial& mat = model.q38->q08[shape->h1a];           // 0x800a2fe0..0x800a2ff0
        if (!(mat.h0e >> 1 & 1)) continue;                              // 0x800a2ff8 tbz #1
        const int32_t idx = sb.wb48++;                                  // 0x800a3004 ldadd
        if (idx >= 0x2000) continue;                                    // 0x800a3008 cmp; b.ge
        const CcsRecordPool& pool = *sb.qb40;                           // 0x800a3010
        const int32_t i = (uint32_t)idx < pool.w08 ? idx : 0;          // 0x800a3020 cmp; csel lo
        CcsShapeRecord& rec = pool.q10[i];                              // 0x800a302c smaddl 0x18
        rec.q10 = shape;                                                // 0x800a3034
        rec.w08 = 0xffffffffu;                                          // 0x800a3038
        rec.h0c = 0;                                                    // 0x800a303c
        rec.q00 = 0;                                                    // 0x800a3040
        const CcsMaterial& own = shape->q08->q38->q08[shape->h1a];    // 0x800a3044..0x800a306c
        any = true;                                                     // 0x800a3078
        rec.h0e = (uint16_t)(((uint32_t)shape->h1e << 2 & 0x10u) | lod | (own.b10 & 0xfu));   // 0x800a3054..0x800a3084
        rec.h0c = (uint16_t)sub;                                        // 0x800a308c
        CcsRecordList& list = *entry.q08;                               // 0x800a3094 ldur [x9, #8]
        const int32_t j = list.w2c++;                                   // 0x800a30a0 ldadd
        list.q20[j] = &rec;                                             // 0x800a30a4 str sxtw
    }
    // (0x800a30b4: ldr wzr, [sb+0xb48], a load without a use)
    if (!light_sign_bits(p, l)) return 0;                               // 0x800a30b8..0x800a3238 (0 / NaN: 0x800a3154)
    if (!any) return 0;                                                 // 0x800a30d8 tbz -> 0x8009ffb8
    const uint32_t old = l.w5f8;                                        // 0x800a30e8 ldset 4
    l.w5f8 = old | 4u;
    if (old >> 2 & 1) return 1;                                         // tbnz #2 -> 0x8009ffbc (w23 = 1)
    const int32_t c = sb.wc40++;                                        // 0x800a30f4 ldadd
    if (c < sb.wc44) sb.qc48[c] = slot;                                 // 0x800a30fc cmp; b.ge; str x26
    return 1;
}

/// 0x800a2cb0..0x800a2d90 (and 0x800a34c4, 0x800a3c6c..0x800a3c80): every shape into [scene+0xc18]'s list
void c18_submit(const CcsM80Model& model, CcsSceneC18& t, const CcsModel80Env& env) {
    const CcsModelParam* p = model.q78 ? model.q78->q18 : nullptr;      // 0x800a2cb0..0x800a2cb8 (x8 = 0 when null)
    const uint32_t n = model.h24;                                       // 0x800a2cbc
    if (n == 0) return;                                                 // cbz -> 0x800a34c4 (w23 = 1)
    const uint32_t w30 = p->w30;                                        // 0x800a2cc8 (U: faults when p is null)
    for (uint32_t k = 0; k != n; k++) {
        const uint16_t id = model.q30[k];                               // 0x800a2ce4..0x800a2ce8
        const CcsM80Shape* shape;
        if (model.vf1f0 == env.g_84ca3100) shape = model.q158[id];      // 0x800a2cf4 cmp; 0x800a2cfc..0x800a2d00
        else shape = hook_model_shape_get(model, id);                   // 0x800a3c6c..0x800a3c74 blr
        const CcsRecordPool& pool = *t.q50;                             // 0x800a2d04
        const uint32_t idx = t.w4c++;                                   // 0x800a2d14 ldadd
        const int32_t i = idx < pool.w08 ? (int32_t)idx : 0;           // 0x800a2d20 cmp; csel lo
        CcsShapeRecord& rec = pool.q10[i];                              // 0x800a2d28 smaddl 0x18
        rec.q10 = shape;                                                // 0x800a2d2c
        rec.w08 = 0xffffffffu;                                          // 0x800a2d30
        rec.h0c = 0;                                                    // 0x800a2d34
        rec.q00 = 0;                                                    // 0x800a2d38
        const CcsMaterial& own = shape->q08->q38->q08[shape->h1a];    // 0x800a2d3c..0x800a2d58
        rec.h0c = (uint16_t)w30;                                        // 0x800a2d5c
        rec.h0e = (uint16_t)((own.b10 & 0xfu) | ((uint32_t)(shape->h1e >> 2) & 1u) << 4);   // and; bfi #4, #1
        CcsRecordList& list = *t.q58;                                   // 0x800a2d6c
        const int32_t j = list.w2c++;                                   // 0x800a2d78 ldadd
        list.q20[j] = &rec;                                             // 0x800a2d7c str sxtw
    }
}

}  // namespace

uint32_t ccs_model_mgr_submit(const CcsM80Model& model, const CcsModel80Env& env) {
    if (model.q38->h2a == 0) return 0;                                  // 0x8009fa10..0x8009fa18 cbnz
    if (!model.q80) return 0;                                           // 0x8009fa6c..0x8009fa70 -> 0x800a3714 (no OR)
    if (model.q80->vf10 != env.g_84ca9eb0)                              // 0x8009fa74..0x8009fa88
        return hook_model80_vf10(*model.q80, model);                    // 0x800a3720..0x800a3734 (w23 = w0)

    CcsScene& scene = *env.scene;                                       // 0x8009fa8c..0x8009fa9c (x21)
    if ((model.q38->h2a & 1) && scene.qb90)                             // 0x8009faa0 tbz w8 (h2a from 0x8009fa14)
        hook_scene_b90_model_update(scene.qb90, model);                 // 0x800a2c3c..0x800a2c44 (result unused)
    CcsModelParam& p = *model.q78->q18;                                 // 0x8009faac..0x8009fab4 (x24; null [model+
                                                                        // 0x78] -> x24 = 0, faults at 0x8009fab8)
    CcsLds* sbp = (p.w88 >> 24 & 8) ? scene.qcc0 : scene.qba8;          // 0x8009fab8..0x8009facc (x20)

    uint32_t w23 = 0;
    bool casters = false;                                               // go to 0x8009faf0
    if (!sbp || !(sbp->bc0c & 1)) {                                     // 0x8009fad0 / 0x8009fad8 -> 0x800a2740
        w23 = 0;
    } else {
        CcsLds& sb = *sbp;
        const uint16_t h2a = model.q38->h2a;                            // 0x8009fae0
        if (h2a >> 1 & 1) {                                             // 0x8009fae4 tbnz #1 -> 0x8009fe0c
            w23 = 0;                                                    // 0x8009fe10
            if (!(sb.bbfc & 1) && !(sb.bbfd & 1))                       // 0x8009fe14 / 0x8009fe1c -> 0x8009ffc0
                w23 = light_submit(model, sb, p, env);                  // 0x8009fe20..0x8009ffbc
            casters = model.q38->h2a >> 2 & 1;                          // 0x8009ffc0..0x8009ffc8 tbnz #2
        } else {
            w23 = 0;                                                    // 0x8009fae8
            casters = h2a >> 2 & 1;                                     // 0x8009faec tbz #2 -> 0x8009ffcc
        }
        if (casters && !(p.w88 >> 24 & 0x40)) {                         // 0x8009faf0 / 0x8009faf4 tbnz #6 -> 0x8009fdfc
            const uint8_t c = (sb.bbfc & 1) ? 1 : sb.bbfd;              // 0x8009faf8..0x8009fb04, 0x800a3140
            if (c != 0) {                                               // 0x8009fb08 cbnz -> 0x800a3124
                w23 |= lds_casters_add_a(sb, model, 2);                 // 0x800a3124..0x800a3138
            } else {
                const uint8_t b = sb.bbfe == 1 ? sb.bbff : 1;           // 0x8009fb0c..0x8009fb18, 0x800a2f28
                if (!(b & 1) && (p.w8c & 1))                            // 0x8009fb1c tbnz #0; 0x8009fb24 tbz #0
                    w23 |= lds_casters_add_b(sb, model, 2);             // 0x8009fb28..0x8009fb34, 0x800a3134..
            }
        }
    }
    // 0x8009ffd0 (also 0x800a2744..0x800a274c and 0x8009fdfc..0x8009fe04)
    if (scene.qc18 && (model.q38->h2a >> 3 & 1)) {                      // 0x8009ffd4 cbz; 0x8009ffe0 tbnz #3
        c18_submit(model, *scene.qc18, env);
        w23 = 1;                                                        // 0x800a2d0c / 0x800a34c4
    }
    // 0x8009ffe4
    if (scene.qb08 && (model.q38->h2a >> 5 & 1))                        // 0x8009ffe8 cbz; 0x8009fff4 tbnz #5
        w23 |= scene_b08_shapes_add(*scene.qb08, model);                // 0x800a3110..0x800a3120
    return w23;                                                         // 0x8009fff8 orr w22, w22, w23
}

}  // namespace hr::port
