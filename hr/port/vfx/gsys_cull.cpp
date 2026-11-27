// UNVERIFIED. vfx_gsys_eset_cull 0x82bf1020; see the header.
#include "port/vfx/gsys_cull.h"

#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"

namespace hr::port::vfx {

bool vfx_gsys_eset_cull(const VfxEmitterSet* eset, const VfxEsetInfo* ei, const VfxGsysGlobals& g, VfxGsysHooks& hooks) {
    using namespace a64;
    if (!eset || !ei) return false;                                       // B0 / B1: w0 = 0
    const VfxCameraBlock* cb = ei->camera;
    if (!cb) return true;                                                 // B2
    const uint32_t k = cb->method - 4;                                    // B3
    if (k <= 0x15 && ((0x201003u >> k) & 1)) return true;                 // B4: methods 4, 5, 16, 25
    const VfxGroupSet* gs = cb->groups;                                   // B6
    const VfxCullView* v = static_cast<const VfxCullView*>(gs->cull_view);
    if (!v) return true;
    if (eset->cull_state && (eset->cull_state[0xb] & 4)) return true;     // B7 / B8
    if (eset->view_cull != 1) return true;                                // B9
    if (g.gsys[0x300] & 4) return true;                                   // B10

    // B11: the radius
    float rad;
    if (eset->cull_radius && *eset->cull_radius != 0.0f) rad = *eset->cull_radius;   // fcmp #0; b.eq: default
    else std::memcpy(&rad, g.defaults + 0x13c, 4);                        // B61
    // B13: the largest scale
    const float sx = eset->scale[0], sy = eset->scale[1], sz = eset->scale[2];
    const float s4 = sx > sz ? sx : sz;
    const float s3 = sy > sz ? sy : sz;                                   // fcsel gt
    const float s = sx > sy ? s4 : s3;
    float c[4] = {0, 0, 0, 0};                                            // B64: the origin
    if (eset->cull_centre) std::memcpy(c, eset->cull_centre, 12);         // B16
    // B17
    const float r = fmul(s, rad);                                         // fmul s0, s1, s0
    float cs[3];
    for (int i = 0; i < 3; i++) cs[i] = fmul(c[i], s);                    // fmul v1, v3, v1.s[0]
    float p[3];
    for (int i = 0; i < 3; i++) {
        float t = fmadd(eset->world[0][i], cs[0], eset->world[3][i]);     // fmla v2, v4, v1.s[0]
        t = fmadd(eset->world[1][i], cs[1], t);
        p[i] = fmadd(eset->world[2][i], cs[2], t);
    }

    if (cb->unk_a8 != -1) {                                               // B55
        if (!(r > 0.0f) && !is_nan(r)) return false;                      // fcmp #0; b.ls (unordered goes on)
        const VfxCullScene* m = static_cast<const VfxCullScene*>(gs->cull_scene);   // B56
        const uint32_t vi = cb->view_index < m->record_count ? cb->view_index : 0;
        const VfxCullRecord* rec =
            reinterpret_cast<const VfxCullRecord*>(m->records + (int64_t)(int32_t)vi * 0x15d0);   // smaddl
        const uint32_t ai = (uint32_t)cb->unk_a8 < rec->sub_count ? (uint32_t)cb->unk_a8 : 0;
        const VfxCullPlanes* pl = reinterpret_cast<const VfxCullPlanes*>(rec->subs + (int64_t)(int32_t)ai * 0x628);
        const int32_t n = pl->count;
        if (n >= 1) {
            for (uint64_t i = 0;; ) {                                      // B58
                const float* q = pl->planes[i < 0x18 ? i : 0];
                float d = fmul(q[0], p[0]);
                d = fmadd(q[1], p[1], d);
                d = fmadd(q[2], p[2], d);
                d = fsub(d, q[3]);
                if (r < d) return false;                                  // b.mi
                i++;
                if ((uint64_t)(uint32_t)n == i) break;                    // B59
            }
        }
    }
    // B18: the camera extra's near / far and side planes
    if (const VfxCullCamera* e = static_cast<const VfxCullCamera*>(cb->camera_extra)) {
        float q[4];
        for (int i = 0; i < 4; i++) {
            float t = fmadd(e->view[0][i], p[0], e->view[3][i]);
            t = fmadd(e->view[1][i], p[1], t);
            q[i] = fmadd(e->view[2][i], p[2], t);
        }
        const float nz = fneg(q[2]);
        if (fsub(e->near_z, r) > nz) return false;                        // b.gt
        if (e->far_z < fsub(nz, r)) return false;                         // b.mi
        float mv[4];
        for (int j = 0; j < 4; j++) {
            float t = fneg(e->planes[j][3]);
            t = fmadd(e->planes[j][1], q[1], t);
            t = fmadd(e->planes[j][0], q[0], t);
            mv[j] = fmadd(e->planes[j][2], q[2], t);
        }
        const float mx = fmaxv4(mv);
        if (!(mx < r)) return false;                                      // b.pl
    }
    // B22: the occluder
    if (eset->occluder_cull != 1) return true;
    const cull::Occluder& o = hooks.view_occluder(v);                     // V+0x608
    const float (*vr)[4] = v->view_rows;
    float z = fmadd(vr[2][0], p[0], vr[2][3]);                            // B23
    z = fmadd(vr[2][1], p[1], z);
    z = fmadd(vr[2][2], p[2], z);
    const float nearest = fneg(fadd(z, r));
    if (o.skip_depth > nearest) return true;                              // b.le not taken: greater, ordered
    float x = fmadd(vr[0][0], p[0], vr[0][3]);                            // B25
    x = fmadd(vr[0][1], p[1], x);
    x = fmadd(vr[0][2], p[2], x);
    float y = fmadd(vr[1][0], p[0], vr[1][3]);
    y = fmadd(vr[1][1], p[1], y);
    y = fmadd(vr[1][2], p[2], y);
    const float vc[3] = {x, y, z};
    const uint32_t t = cull::cull_occluder_sphere_test(o, vc, r, nearest);   // 0x82bf1250..0x82bf1474, inlined
    return t != 1;                                                        // B51: cmp w9, #1
}

}  // namespace hr::port::vfx
