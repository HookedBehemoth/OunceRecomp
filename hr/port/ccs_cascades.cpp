// Verified against 0x8009f9f8 .. 0x8009fdf8, 0x800a1e9c .. 0x800a2008, 0x800a2754 .. 0x800a2768, 0x800a2c84 .. 0x800a2c90, 0x800a34cc .. 0x800a34e0, 0x800a37b0 .. 0x800a382c, 0x800a38dc .. 0x800a3950, 0x800a398c .. 0x800a3ad0 by line on 2026-11-27: 1 deviation fixed
//   ccs_cube_cull: the sphere path's empty mask (0x8009fc74 -> 0x8009fa0c) now reports w18 = 0 as set (the loop
//   zeroed w18 at 0x8009fbc8); it reported the register as untouched.
// cull_cpu_shapes region E1 (header: hr/port/ccs_cascades.h). Addresses are work/re-scratch/p2/ccs.s's.
#include "port/ccs_cascades.h"

#include <cstring>

#include "port/camera_aabb_test.h"
#include "port/cube_record_add.h"
#include "port/model_cube_cull.h"

namespace hr::port {

CcsCubeResult ccs_cube_cull(CcsModel& model, uint32_t views_result, const CcsCtx& ctx, uint32_t f8,
                            const CcsCubeGlobals& g) {
    CcsCubeResult res;
    model.w0c = views_result;                                           // 0x8009f9fc
    if (!(model.q38->b24 >> 5 & 1)) return res;                         // 0x8009fa08 -> 0x8009fa0c (w22 = 0)
    if (ctx.q30f0_f18 == nullptr) return res;                           // 0x8009fb40
    if (ctx.q2f08->b540 != 1) return res;                               // 0x8009fb50
    CcsCubeSet& set = *ctx.q30f0_f18;                                   // x20 = x21 + 0xf18
    if (model.q00->vf258 != kModelCubeCullDefault) {                    // 0x8009fb6c -> 0x800a38dc
        res.w22 = hook_ccs_model_cube_cull(model, set, f8 != 0);
        return res;                                                     // 0x800a34dc -> 0x8009fa10
    }

    // the inline model_cube_cull
    int32_t n = set.w00;                                                // w11
    if (n == 0) return res;                                             // 0x8009fb78
    uint32_t mask;                                                      // w18
    if (f8 == 0) {                                                      // 0x8009fb80 -> 0x800a2c84
        mask = ~(0xffffffffu << ((uint32_t)n & 31));
    } else if (model.q48 == nullptr) {                                  // 0x8009fb8c
        uint32_t gate;                                                  // w0
        const uint64_t f10 = model.q90->vf10;
        if (f10 == g.g_84cb5d20) {
            gate = 1;                                                   // 0x8009fba8
        } else if (f10 == kQueryGateOff) {
            gate = 0;                                                   // 0x800a2764
        } else {
            gate = hook_cull_sphere_gate(model.o90);                    // 0x800a3ac8
            n = set.w00;
        }
        if (n < 1) return res;                                          // 0x8009fbb4
        const uint32_t adjust = gate & ((model.h12 & 4u) >> 2);         // w25
        mask = 0;
        int64_t k = 0;                                                  // x24
        do {
            const float* sp = model.q60;                                // x28 (0x8009fbd4)
            float copy[4] = {0, 0, 0, 0};                               // stp xzr, xzr, [x29, #-0xc0]
            if (adjust != 0) {                                          // 0x800a38fc..0x800a3950
                std::memcpy(copy, sp, 16);
                CcsCubeQuery q;                                         // sp+0x8c0
                q.w00 = 2;
                q.q08 = &model;
                q.q10 = 0, q.q18 = 0;
                q.w20 = (uint32_t)k;
                q.q28 = set.q08[k];
                q.q30 = copy;
                q.q38 = nullptr, q.q40 = nullptr;
                hook_ccs_cube_query(model.o90, q);
                sp = copy;
            }
            if (cube_sphere_in(*set.q08[k], sp)) mask |= 1u << ((uint32_t)k & 31);   // 0x8009fbe0..0x8009fc58
            k = k + 1;
        } while (k < (int64_t)set.w00);                                 // 0x8009fc64 ldrsw; b.lt
        if (mask == 0) {                                                // 0x8009fc74 (w18 = 0 here)
            res.w18 = 0, res.w18_set = true;
            return res;
        }
    } else {                                                            // 0x800a1e9c
        const CcsInstanceSet& X = *model.q48;                           // x24
        uint32_t gate;
        if (model.q90->vf10 == g.g_84cb5d20) {
            gate = 1;                                                   // 0x800a1eb8 (no 0x8366cb30 test here)
        } else {
            gate = hook_cull_sphere_gate(model.o90);                    // 0x800a3990
            n = set.w00;
        }
        if (n < 1) {
            mask = 0;                                                   // 0x800a34d0
        } else {
            const uint32_t boxq = (gate & 1) ? (uint32_t)(model.h12 >> 3 & 1) : 0u;   // 0x800a1ec4 / 0x800a399c
            if (boxq == 0) {                                            // 0x800a1ee0..0x800a1ffc
                mask = 0;
                const uint64_t cnt = (uint32_t)n;                       // mov w11, w11
                uint64_t k = 0;
                do {
                    const uint32_t bit = camera_aabb_test(set.q08[k]->b1f0, X.f74, X.f80) ? 1u << ((uint32_t)k & 31) : 0u;
                    k = k + 1;
                    mask |= bit;
                } while (cnt != k);
            } else {                                                    // 0x800a39a4..0x800a3aa8
                float mn[3], mx[3];                                     // x29-0xc0, x29-0x58: copied once
                std::memcpy(mn, X.f74, 12);
                std::memcpy(mx, X.f80, 12);
                CcsCubeQuery q;
                q.w00 = 3;
                q.q08 = &model;
                q.q10 = 0, q.q18 = 0;
                q.w20 = 0;
                q.q28 = set.q08[0];
                q.q30 = nullptr;
                q.q38 = mn, q.q40 = mx;
                hook_ccs_cube_query(model.o90, q);
                mask = camera_aabb_test(set.q08[0]->b1f0, mn, mx) & 1u;   // 0x800a3a18
                if (set.w00 >= 2) {                                     // 0x800a3a24
                    int64_t k = 1;                                      // x25
                    do {
                        q.w00 = 3;
                        q.q08 = &model;
                        q.q10 = 0, q.q18 = 0;
                        q.w20 = (uint32_t)k;
                        q.q28 = set.q08[k];
                        q.q30 = nullptr;
                        q.q38 = mn, q.q40 = mx;
                        hook_ccs_cube_query(model.o90, q);
                        const bool in = camera_aabb_test(set.q08[k]->b1f0, mn, mx);   // 0x800a3a7c
                        const uint32_t bit = in ? 1u << ((uint32_t)k & 31) : 0u;
                        k = k + 1;
                        mask |= bit;
                    } while (k < (int64_t)set.w00);                     // 0x800a3a9c ldrsw; b.lt
                }
            }
        }
        if (mask == 0) {                                                // 0x800a2004 / 0x8009fc74
            res.w18 = 0, res.w18_set = true;
            return res;
        }
    }
    res.w18 = mask, res.w18_set = true;

    // 0x8009fc78: the shapes' records
    const uint32_t count = model.h24;
    if (count == 0) {
        res.w22 = 1;                                                    // 0x800a34d8
        return res;
    }
    const int32_t lmax = (int32_t)((uint32_t)model.b17 - 1u);           // sub w10, w10, #1
    const int32_t lod = set.w04 < lmax ? set.w04 : lmax;                // csel lt
    for (uint32_t i = 0; i < count; i++) {                              // x25 += 2 up to 2·count
        const uint16_t index = model.q30[i];                            // w1
        const CcsShape* sh;                                             // x20
        if (model.q00->vf1f0 == g.g_84ca3100) sh = model.q158[index];   // 0x8009fce0
        else sh = hook_ccs_model_shape(model, index);                   // 0x800a37c4
        if (model.q38->q08[(uint64_t)sh->h1a * 0x14] & 0xc) {          // 0x8009fcfc
            const int32_t sel = cull_cube_record_add(set, *sh, mask, (uint32_t)lod, g);   // 0x8009fd04..0x8009fdcc
            if (sel != -1) model.q38->w18 |= 0x20u << ((uint32_t)sel & 31);              // 0x8009fdd0..0x8009fde0
        }
        res.w22 = 1;                                                    // 0x8009fdec
    }
    return res;                                                         // 0x8009fdf8 -> 0x8009fa10
}

}  // namespace hr::port
