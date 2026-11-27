// Verified against 0x8363c470 .. 0x8363c968 by line on 2026-11-27: 0 deviations fixed (hr/port/ccs_view_cull_variants.h)
// The per-view instance cull's template (header: hr/port/ccs_view_cull_variants.h). The body is cull_instances_view's
// (hr/port/cull_instances_view.cpp, entry 76, its block names), the parts the entry bits select are `if constexpr`;
// addresses of entry 80 (group 20) / 32 (group 8) / 77 / 78 where a part is theirs.
#include "port/ccs_view_cull_variants.h"

#include <array>
#include <cmath>
#include <cstring>
#include <utility>

#include "port/a64.h"
#include "port/instance_lod.h"

namespace hr::port {

namespace {

/// The first view's tail on an instance record (as the model view loop's on T+0x50)
template <bool G0, bool G1>
void record_tail(const CcsInstanceCull& a, Instance& I, InstanceViewRecord& rec, uint32_t view,
                 const CcsQueryGlobals& qg) {
    CcsQueryExt& x = ccs_instance_record_ext(I, view);
    if constexpr (G0 && G1) {
        cull_query_rotate(a.self, rec, x, view, a.count, true, qg);              // 0x8363cff8
    } else if constexpr (G0) {
        cull_query_rotate(a.self, rec, x, view, a.count, false, qg);
    } else if constexpr (G1) {
        x.q30 = 0;                                                               // stp xzr, xzr [rec+0x30]
        x.f38 = 0;
        x.w3c = 0;
        const int32_t slots = (int32_t)((uint32_t)hook_ccs_model_query_count(a.self) * (uint32_t)a.count);
        rec.w28 = (uint32_t)slots;
        rec.q18 = slots >= 1 ? hook_ccs_query_alloc(qg.pool, slots) : 0;         // 0x8363bb68
    } else {
        rec.w28 = 0;                                                             // entry 66
        rec.q18 = 0;
        x.q30 = 0;
        x.f38 = 0;
        x.w3c = 0;
    }
}

}  // namespace

template <uint32_t E>
bool ccs_instance_cull(const CcsInstanceCull& a, const LodGlobals& lg, const CullGlobals& cg,
                       const CcsQueryGlobals& qg) {
    constexpr uint32_t G = E >> 2;
    constexpr bool First = E & 2, Last = E & 1;
    constexpr bool G0 = G & 1, G1 = G & 2, G2 = G & 4, G3 = G & 8, G4 = G & 16;
    const CullModel& model = *a.model;
    CcsViewRecord& ctx = *a.r;
    const CcsView* V = ctx.q00;
    const uint32_t flags16 = a.flags & 0xffff;
    const uint32_t view = V->h000;
    const uint8_t* T = model.q40 + ((uint64_t)view << 8);
    const CameraRecord* C = &V->q018[model.q38->b22]->base;
    [[maybe_unused]] const Occluder* O = nullptr;
    if constexpr (G4) O = (a.flags >> 4 & 1) ? V->q818 : nullptr;
    InstanceSet* M = model.q48;
    VisibleList& L = M->q38[M->w30 > view ? view : 0];
    L.q08 = nullptr;
    L.w00 = 0;
    L.q08 = cg.arena_cursor;
    const int32_t n = (flags16 & 0x20) ? model.b17 : 1;
    const uint32_t gate = hook_cull_sphere_gate(model.o90);

    LodParams P;
    P.q00 = T;
    P.q08 = C;
    P.q18 = model.q88;
    P.w20 = view;
    P.w2c = n;
    P.f30 = V->f008;

    uint64_t visible = 0;
    const uint32_t count = M->h24;
    if (count != 0) {
        const uint32_t adjust = gate & ((model.h12 & 4u) >> 2);
        const uint32_t view_bit = 1u << (view & 31);
        for (uint32_t k = 0; k < count; k++) {
            Instance& I = *M->q10[k];
            if (!(I.h86 >> 6 & 1)) continue;
            InstanceViewRecord& rec = I.q08[view];
            rec.w08 = 0;
            if constexpr (First) record_tail<G0, G1>(a, I, rec, view, qg);
            if (!(I.h86 & 1)) {
                if constexpr (Last) hook_ccs_instance_lod_flush(I);              // 0x8363caf8
                continue;
            }
            if (!(I.w70 & view_bit)) {                                           // b.eq 0x8363caf4 (entry 77)
                if constexpr (Last) hook_ccs_instance_lod_flush(I);
                continue;
            }

            ctx.w10 = ctx.w24;
            const float* sp = I.q28;
            float copy[4];
            if (adjust != 0) {
                std::memcpy(copy, I.q28, 16);
                sp = copy;
                SphereHookArgs h;
                h.w00 = 2;
                h.q08 = &model;
                h.q10 = &I;
                h.w20 = view;
                h.q28 = C;
                h.q30 = copy;
                hook_cull_sphere_adjust(model.o90, h);
            }

            const float z = std::fma(C->fa8[2][2], sp[2], std::fma(C->fa8[2][0], sp[0], C->fa8[2][1] * sp[1])) +
                            C->fa8[2][3];
            rec.f10 = z;
            float ps;
            if (z >= 0.0f || std::isnan(z)) ps = 3.4028235e38f;
            else ps = -(C->f1e0 * sp[3]) / z;
            rec.f0c = ps;
            const float zr = z + sp[3];
            P.q10 = sp;
            P.q38 = &I;
            P.w24 = 0;
            P.w28 = ctx.b2c;
            P.w40 = 1;
            ctx.f1c = ctx.f1c > zr ? ctx.f1c : zr;
            ctx.f28 = ctx.f28 > ps ? ctx.f28 : ps;

            if constexpr (G4) {
                bool culled;
                if (O) {
                    const float r = sp[3];
                    const float rz = rec.f10;
                    const float d = r - rz;
                    if (C->f1c8 > d || std::isnan(C->f1c8) || std::isnan(d)) {
                        culled = true;
                    } else {
                        const float vx =
                            std::fma(C->fa8[0][2], sp[2], std::fma(C->fa8[0][0], sp[0], C->fa8[0][1] * sp[1])) + C->fa8[0][3];
                        const float vy =
                            C->fa8[1][3] + std::fma(C->fa8[1][2], sp[2], std::fma(C->fa8[1][0], sp[0], sp[1] * C->fa8[1][1]));
                        float m[4];
                        for (int i = 0; i < 4; i++)
                            m[i] = std::fma(C->f08[i][2], rz, std::fma(C->f08[i][1], vy, C->f08[i][0] * vx)) - C->f08[i][3];
                        if (!(fmaxv4(m) < r)) {
                            culled = true;
                        } else {
                            const float nearest = -rz - r;
                            if (nearest < O->f6a0) {
                                culled = false;
                            } else {
                                const float vc[3] = {vx, vy, rz};
                                const uint32_t t = cull_occluder_sphere_test(*O, vc, r, nearest);
                                if (!(t & 1)) {
                                    culled = false;
                                } else if (t & 6) {
                                    P.w24 = P.w24 | (t & 6);
                                    culled = false;
                                } else {
                                    culled = true;
                                }
                            }
                        }
                    }
                } else {
                    const float rz = rec.f10;
                    const float r = sp[3];
                    if (C->f1c8 - r > -rz) {
                        culled = true;
                    } else {
                        const float vx =
                            C->fa8[0][3] + std::fma(C->fa8[0][2], sp[2], std::fma(C->fa8[0][1], sp[1], C->fa8[0][0] * sp[0]));
                        const float vy =
                            C->fa8[1][3] + std::fma(C->fa8[1][2], sp[2], std::fma(C->fa8[1][1], sp[1], C->fa8[1][0] * sp[0]));
                        float m[4];
                        for (int i = 0; i < 4; i++)
                            m[i] = std::fma(C->f08[i][2], rz, std::fma(C->f08[i][1], vy, C->f08[i][0] * vx)) - C->f08[i][3];
                        culled = !(fmaxv4(m) < r);
                    }
                }
                if (culled) {
                    const uint8_t b = ctx.q08->b022;
                    const uint32_t keep = b == 0 ? 0xfffffffcu : ~(1u << (b & 31));
                    ctx.w10 = keep & ctx.w10;
                }
            }
            if constexpr (G2) {                                                  // 0x8363d758..0x8363d7cc
                const uint8_t b22 = ctx.q08->b022;
                const uint32_t vb = b22 == 0 ? 3u : 1u << (b22 & 31);
                if ((vb & ctx.w10) != 0 && (I.h86 >> 9 & 1)) {
                    CcsInstance90* q = ccs_instance_q90(I);
                    if (q) {
                        const uint32_t bit = 1u << (ctx.q00->h000 & 31);
                        if (ctx.f1c < ctx.q00->f004) {                           // b.pl skips
                            q->h012 = (uint16_t)(q->h012 | bit);
                            ctx.b1b = ctx.b1b | 2;
                        } else {
                            q->h012 = (uint16_t)(q->h012 & ~bit);
                        }
                    }
                }
            }
            if constexpr (G3) cull_cascade_mask_instance(rec.f0c, ctx, *a.kae0, sp);   // 0x83630a38
            const uint32_t mask = ctx.w10;
            if (mask == 0) continue;

            rec.w08 = mask;
            instance_lod_choose(rec, P, lg);
            instance_lod_nibble_store(I, rec.b14, view, cg.frame_parity);
            if constexpr (Last) hook_ccs_instance_lod_flush(I);                  // 0x8363cd38
            uint32_t m3 = rec.w08;
            if (m3 & 1) {
                if (rec.b15 == 0) {
                    ReadbackSet* rb = a.readback;
                    const uint32_t ri = rb->w130 > view ? view : 0;
                    ReadbackRecord& R = rb->q138[ri];
                    if ((0x600u & ~(uint32_t)R.h54dc) == 0) {
                        ReadbackQueue& Q = R.q54e8[R.b54e1];
                        const uint32_t slot = Q.w10;
                        Q.w10 = slot + 1;
                        if (slot < Q.w00) {
                            ReadbackEntry& e = Q.q08[(int32_t)slot];
                            e.b00 = 1;
                            e.q08 = &I;
                        }
                    }
                }
                m3 = rec.w08;
            }
            if (m3 == 0) continue;
            visible = m3 | visible;
            cull_visible_list_add(L, I, (int32_t)view, m3, rec.b14);
            if (I.h86 >> 3 & 1) ctx.b1b = ctx.b1b | 1;
        }
    }
    hook_cull_arena_commit(L, a.arena);
    ctx.w10 = (uint32_t)visible;
    return visible != 0;
}

namespace {

using Entry = bool (*)(const CcsInstanceCull&, const LodGlobals&, const CullGlobals&, const CcsQueryGlobals&);

template <uint32_t... I>
constexpr auto make_table(std::integer_sequence<uint32_t, I...>) {
    return std::array<Entry, sizeof...(I)>{&ccs_instance_cull<I>...};
}

constexpr auto kTable = make_table(std::make_integer_sequence<uint32_t, 128>{});   // 0x84c2f838

}  // namespace

uint32_t ccs_instance_cull_call(uint32_t entry, const CcsInstanceCull& a, const LodGlobals& lg, const CullGlobals& cg,
                                const CcsQueryGlobals& qg) {
    entry &= 127;
    return kTable[entry](a, lg, cg, qg) ? 1u : 0u;
}

}  // namespace hr::port
