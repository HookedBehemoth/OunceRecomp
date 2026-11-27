// Verified against 0x8366c1d0 .. 0x8366c580, 0x8009fbe0 .. 0x8009fc5c (cube_sphere_in) by line on 2026-11-27: 0 deviations fixed
// model_cube_cull (header: hr/port/model_cube_cull.h). Blocks as `re fn 0x8366c1d0` prints them.
#include "port/model_cube_cull.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/camera_aabb_test.h"
#include "port/cube_record_add.h"

namespace hr::port {

bool cube_sphere_in(const CcsCubeCamera& c, const float s[4]) {
    const float x = s[0], y = s[1], z = s[2], r = s[3];                  // ldp s0, s5; ldp s5, s0, [+8]
    float p[4];
    for (int i = 0; i < 4; i++) {
        float v = c.f108[0][i] * x;                                     // fmul v6, v1, v0.s[0]
        v = std::fma(c.f108[1][i], y, v);                               // fmla v6, v2, v5.s[0]
        v = std::fma(c.f108[2][i], z, v);                               // fmla v6, v3, v5.s[0]
        p[i] = c.f108[3][i] + v;                                        // fadd v1, v4, v6
    }
    const float nz = -p[2];                                             // fneg s2
    if (c.f1c8 - r > nz) return false;                                  // fsub; fcmp; b.gt
    const float far_d = nz - r;
    if (c.f1cc < far_d) return false;                                   // fcmp s3, s2; b.mi
    float d[4];
    for (int j = 0; j < 4; j++) {                                       // ld4 {v2..v5}, [c+8]
        float v = c.f008[j][0] * p[0];                                  // fmul v6, v2, v1.s[0]
        v = std::fma(c.f008[j][1], p[1], v);                            // fmla v6, v3, v1.s[1]
        v = std::fma(c.f008[j][2], p[2], v);                            // fmla v6, v4, v1.s[2]
        d[j] = v - c.f008[j][3];                                        // fsub v1, v6, v5
    }
    return fmaxv4(d) < r;                                               // fcmp s1, s0; b.pl skips (>= or NaN)
}

uint32_t model_cube_cull(CcsModel& model, CcsCubeSet& set, bool box, const CcsCubeGlobals& g) {
    if (set.w00 == 0) return 0;                                         // B0 -> B14
    uint32_t mask;                                                      // w21
    if (!box) {                                                         // B1 -> B20
        mask = ~(0xffffffffu << ((uint32_t)set.w00 & 31));
    } else if (model.q48 == nullptr) {                                  // B2 -> B3
        const uint32_t gate = hook_cull_sphere_gate(model.o90);
        if (set.w00 < 1) return 0;                                      // B3 -> B12
        const uint32_t adjust = gate & ((model.h12 & 4u) >> 2);         // B4 (w9)
        mask = 0;
        int64_t k = 0;
        do {                                                            // B5
            const float* sp = model.q60;                                // x23
            float copy[4] = {0, 0, 0, 0};                               // stp xzr, xzr, [sp, #8]
            if (adjust != 0) {                                          // B29
                std::memcpy(copy, sp, 16);
                CcsCubeQuery q;                                         // sp+0x28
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
            const CcsCubeCamera& c = *set.q08[k];                       // B6
            if (cube_sphere_in(c, sp)) mask |= 1u << ((uint32_t)k & 31);   // B9
            k = k + 1;                                                  // B10
        } while (k < (int64_t)set.w00);                                 // ldrsw; b.lt
        if (mask == 0) return 0;                                        // B11 -> B12
    } else {                                                            // B15
        const CcsInstanceSet& X = *model.q48;                           // x24
        const uint32_t gate = hook_cull_sphere_gate(model.o90);
        const int32_t n = set.w00;                                      // w23
        if (n < 1) {
            mask = 0;                                                   // B28
        } else if (!(gate & ((model.h12 & 8u) >> 3) & 1)) {            // B16 -> B17
            mask = 0;
            for (uint64_t k = 0; k != (uint64_t)(uint32_t)n; k++)      // B18 (cmp x23, x22; b.ne)
                if (camera_aabb_test(set.q08[k]->b1f0, X.f74, X.f80)) mask |= 1u << ((uint32_t)k & 31);
        } else {                                                        // B30
            float mn[3], mx[3];                                         // sp+8, sp+0x18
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
            mask = camera_aabb_test(set.q08[0]->b1f0, mn, mx) & 1u;
            if (set.w00 >= 2) {                                         // B31
                int64_t k = 1;                                          // x28 = x27 - 1
                do {                                                    // B32
                    q.w00 = 3;
                    q.q08 = &model;
                    q.q10 = 0, q.q18 = 0;
                    q.w20 = (uint32_t)k;
                    q.q28 = set.q08[k];
                    q.q30 = nullptr;
                    q.q38 = mn, q.q40 = mx;
                    hook_ccs_cube_query(model.o90, q);
                    if (camera_aabb_test(set.q08[k]->b1f0, mn, mx)) mask |= 1u << ((uint32_t)k & 31);
                    k = k + 1;
                } while (k < (int64_t)set.w00);                         // ldrsw x8, [x19]; cmp x27, x8; b.lt
            }
        }
        if (mask == 0) return 0;                                        // B11 -> B12
    }

    // B21: the shapes' records
    const int32_t lmax = (int32_t)((uint32_t)model.b17 - 1u);
    const int32_t lod = set.w04 < lmax ? set.w04 : lmax;                // csel lt (w22)
    const uint32_t count = model.h24;
    for (uint32_t i = 0; i < count; i++) {                              // B23
        const CcsShape* sh = hook_ccs_model_shape(model, model.q30[i]); // vfunc +0x1f0, never devirtualized here
        if (!(model.q38->q08[(uint64_t)sh->h1a * 0x14] & 0xc)) continue;
        const int32_t sel = cull_cube_record_add(set, *sh, mask, (uint32_t)lod, g);   // B24
        if (sel == -1) continue;
        model.q38->w18 |= 0x20u << ((uint32_t)sel & 31);                // B25
    }
    return 1;                                                           // B27
}

}  // namespace hr::port
