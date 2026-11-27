// Verified against 0x8363c470 .. 0x8363c96c by line on 2026-11-27: 0 deviations fixed
// The per-view instance cull (header: hr/port/cull_instances_view.h). Blocks as `re fn 0x8363c470` prints them.
#include "port/cull_instances_view.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/instance_lod.h"

namespace hr::port {

bool cull_instances_view(const CullModel& model, CullContext& ctx, ReadbackSet* readback, uint32_t flags,
                         int32_t arena, const LodGlobals& lg, const CullGlobals& cg) {
    // B0..B3
    const CullView* V = ctx.q00;
    const uint32_t flags16 = flags & 0xffff;
    const uint32_t view = V->h000;                                        // w23
    const uint8_t* T = model.q40 + ((uint64_t)view << 8);                 // x25
    const CameraRecord* C = V->q018[model.q38->b22];                      // x21
    const Occluder* O = (flags >> 4 & 1) ? V->q818 : nullptr;             // [sp+0x48]
    InstanceSet* M = model.q48;
    VisibleList& L = M->q38[M->w30 > view ? view : 0];                    // x12 (csel hi)
    L.q08 = nullptr;
    L.w00 = 0;
    L.q08 = cg.arena_cursor;                                              // 0x8363c524
    const int32_t n = (flags16 & 0x20) ? model.b17 : 1;                   // w26 (csinc)
    const uint32_t gate = hook_cull_sphere_gate(model.o90);               // 0x8363c540

    LodParams P;                                                          // sp+0x58
    P.q00 = T;
    P.q08 = C;
    P.q10 = nullptr;
    P.q18 = model.q88;
    P.w20 = view;
    P.w24 = 0;
    P.w28 = 0;
    P.w2c = n;
    P.f30 = V->f008;
    P.q38 = nullptr;
    P.w40 = 0;

    uint64_t visible = 0;                                                 // [sp+0x40]
    const uint32_t count = M->h24;
    if (count != 0) {                                                     // B4
        const uint32_t adjust = gate & ((model.h12 & 4u) >> 2);           // [sp+0x3c]
        const uint32_t view_bit = 1u << (view & 31);                      // [sp+0x54]
        for (uint32_t k = 0; k < count; k++) {                            // B5..B10 (a prefetch of the next)
            Instance& I = *M->q10[k];
            if (!(I.h86 >> 6 & 1)) continue;                              // B7
            InstanceViewRecord& rec = I.q08[view];                        // B8 (x28)
            rec.w08 = 0;
            if (!(I.h86 & 1)) continue;
            if (!(I.w70 & view_bit)) continue;                            // B11

            ctx.w10 = ctx.w24;                                            // B12
            const float* sp = I.q28;                                      // x26
            float copy[4];                                                // sp+0xa0
            if (adjust != 0) {                                            // B13
                std::memcpy(copy, I.q28, 16);
                sp = copy;
                SphereHookArgs a;
                a.w00 = 2;
                a.q08 = &model;
                a.q10 = &I;
                a.q18 = 0;
                a.w20 = view;
                a.q28 = C;
                a.q30 = copy;
                a.q38 = 0;
                a.q40 = 0;
                hook_cull_sphere_adjust(model.o90, a);
            }

            // B14..B17: the record (z, the screen size) and the context's maxima
            const float z = std::fma(C->fa8[2][2], sp[2], std::fma(C->fa8[2][0], sp[0], C->fa8[2][1] * sp[1])) +
                            C->fa8[2][3];
            rec.f10 = z;
            float ps;
            if (z >= 0.0f || std::isnan(z)) ps = 3.4028235e38f;           // B16 (b.pl)
            else ps = -(C->f1e0 * sp[3]) / z;                             // B15 (fnmul, fdiv)
            rec.f0c = ps;
            const float zr = z + sp[3];
            P.q10 = sp;
            P.q38 = &I;
            P.w24 = 0;
            P.w28 = ctx.b2c;
            P.w40 = 1;
            ctx.f1c = ctx.f1c > zr ? ctx.f1c : zr;                        // fcsel gt
            ctx.f28 = ctx.f28 > ps ? ctx.f28 : ps;

            bool culled;
            if (O) {                                                      // B18..B23, B40
                const float r = sp[3];
                const float rz = rec.f10;
                const float d = r - rz;
                if (C->f1c8 > d || std::isnan(C->f1c8) || std::isnan(d)) {   // b.hi: greater or unordered
                    culled = true;
                } else {
                    const float vx = std::fma(C->fa8[0][2], sp[2], std::fma(C->fa8[0][0], sp[0], C->fa8[0][1] * sp[1])) +
                                     C->fa8[0][3];
                    const float vy = C->fa8[1][3] +
                                     std::fma(C->fa8[1][2], sp[2], std::fma(C->fa8[1][0], sp[0], sp[1] * C->fa8[1][1]));
                    float m[4];
                    for (int i = 0; i < 4; i++)
                        m[i] = std::fma(C->f08[i][2], rz, std::fma(C->f08[i][1], vy, C->f08[i][0] * vx)) - C->f08[i][3];
                    const float mx = fmaxv4(m);
                    if (!(mx < r)) {                                      // b.pl
                        culled = true;
                    } else {
                        const float nearest = -rz - r;                    // B20
                        if (nearest < O->f6a0) {
                            culled = false;
                        } else {
                            const float vc[3] = {vx, vy, rz};             // sp+0xb0
                            const uint32_t t = cull_occluder_sphere_test(*O, vc, r, nearest);   // B21
                            if (!(t & 1)) {
                                culled = false;
                            } else if (t & 6) {                           // B22, B40
                                P.w24 = P.w24 | (t & 6);
                                culled = false;
                            } else {
                                culled = true;                            // B23
                            }
                        }
                    }
                }
            } else {                                                      // B24, B25
                const float rz = rec.f10;
                const float r = sp[3];
                const float nz = -rz;
                if (C->f1c8 - r > nz) {                                   // b.gt
                    culled = true;
                } else {
                    // (ld4 .2s from C+0xa8: rows 0 and 1 side by side, the x term the product, y and z fused)
                    const float vx = C->fa8[0][3] + std::fma(C->fa8[0][2], sp[2], std::fma(C->fa8[0][1], sp[1], C->fa8[0][0] * sp[0]));
                    const float vy = C->fa8[1][3] + std::fma(C->fa8[1][2], sp[2], std::fma(C->fa8[1][1], sp[1], C->fa8[1][0] * sp[0]));
                    float m[4];
                    for (int i = 0; i < 4; i++)
                        m[i] = std::fma(C->f08[i][2], rz, std::fma(C->f08[i][1], vy, C->f08[i][0] * vx)) - C->f08[i][3];
                    const float mx = fmaxv4(m);
                    culled = !(mx < r);                                   // b.pl
                }
            }

            uint32_t mask;
            if (culled) {                                                 // B34
                const uint8_t b = ctx.q08->b22;
                const uint32_t keep = b == 0 ? 0xfffffffcu : ~(1u << (b & 31));
                mask = keep & ctx.w10;
                ctx.w10 = mask;
            } else {
                mask = ctx.w10;                                           // B26
            }
            if (mask == 0) continue;                                      // B27

            // B28..B33: the LOD, the read-back request, the visible list
            rec.w08 = mask;
            instance_lod_choose(rec, P, lg);
            instance_lod_nibble_store(I, rec.b14, view, cg.frame_parity);
            uint32_t m3 = rec.w08;
            if (m3 & 1) {
                if (rec.b15 == 0) {                                       // B35..B37
                    const uint32_t ri = readback->w130 > view ? view : 0;
                    ReadbackRecord& R = readback->q138[ri];
                    if ((0x600u & ~(uint32_t)R.h54dc) == 0) {
                        ReadbackQueue& Q = R.q54e8[R.b54e1];
                        const uint32_t slot = Q.w10;                      // ldadd
                        Q.w10 = slot + 1;
                        if (slot < Q.w00) {
                            ReadbackEntry& e = Q.q08[(int32_t)slot];
                            e.b00 = 1;
                            e.q08 = &I;
                        }
                    }
                }
                m3 = rec.w08;                                             // B30
            }
            if (m3 == 0) continue;                                        // B31
            visible = m3 | visible;                                       // B32
            cull_visible_list_add(L, I, (int32_t)view, m3, rec.b14);
            if (I.h86 >> 3 & 1) ctx.b1b = ctx.b1b | 1;                    // B33
        }
    }
    hook_cull_arena_commit(L, arena);                                     // B39
    ctx.w10 = (uint32_t)visible;
    return visible != 0;
}

}  // namespace hr::port
