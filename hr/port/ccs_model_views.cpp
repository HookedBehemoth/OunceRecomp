// Verified against 0x8364f5d0 .. 0x8366c1d0, 0x8009bd3c .. 0x8009bdd4 by line on 2026-11-27: 1 deviation fixed
//   (the list: hr/port/ccs_model_views.h)
// The model's view loop (header: hr/port/ccs_model_views.h). Addresses are entry 31's (0x8365d720..0x8365dfc8, index
// bits 0..4: every call), as `work/re-scratch/p2/tools/dis.py 0x8365d720 0x8365dfd0`; entry 0's (0x8364f5d0) where
// a bit drops a part. The parts a bit selects are `if constexpr`.
#include "port/ccs_model_views.h"

#include <array>
#include <cmath>
#include <cstring>
#include <utility>

#include "port/ccs_camera_aabb.h"
#include "port/ccs_model_sphere.h"

namespace hr::port {

namespace {

const CcsCamera& camera_of(const CcsViewRecord& r) { return *r.q00->q018[r.q08->b022]; }

/// mov 3 / lsl 1, b22; csel eq: the record's view bits
uint32_t view_bits(uint8_t b22) { return b22 == 0 ? 3u : 1u << (b22 & 31); }

/// T+0x68..+0x8f at the record's exits (index bits 0 and 1)
template <bool B0, bool B1>
void query_tail(CcsViewsModel& model, CcsLodBlock& T, uint32_t view, int32_t count, const CcsGlobals& g) {
    if constexpr (B0 && B1) {
        cull_query_rotate(model.self, T.r50, T.x70, view, count, true, g.query);      // 0x8365de58 / 0x8365df34
    } else if constexpr (B0) {
        cull_query_rotate(model.self, T.r50, T.x70, view, count, false, g.query);
    } else if constexpr (B1) {
        T.x70.q30 = 0;                                                               // stp xzr, xzr [T+0x80]
        T.x70.f38 = 0;
        T.x70.w3c = 0;
        const int32_t slots = (int32_t)((uint32_t)hook_ccs_model_query_count(model.self) * (uint32_t)count);
        T.r50.w28 = (uint32_t)slots;
        T.r50.q18 = slots >= 1 ? hook_ccs_query_alloc(g.query.pool, slots) : 0;
    } else {
        T.r50.w28 = 0;                                                               // 0x8364fa54 / 0x8364fa78
        T.r50.q18 = 0;
        T.x70.q30 = 0;
        T.x70.f38 = 0;
        T.x70.w3c = 0;
    }
}

/// 0x8365dea8..0x8365df20: the read-back request of the model (T+0x58 bit 0, T+0x65 == 0)
void request_readback(const CcsViewsModel& model, const CcsLodBlock& T, const CcsCalc& k, uint32_t view) {
    if (!(T.r50.w08 & 1) || T.r50.b15 != 0) return;
    CcsReadbackRecord& rr = k.q138[k.w130 > view ? view : 0];                        // csel hi
    if ((0x600u & ~(uint32_t)rr.h54dc) != 0) return;                                // bics
    CcsReadbackQueue& q = rr.q54e8[rr.b54e1];
    const uint32_t slot = q.w10;                                                     // ldadd
    q.w10 = slot + 1;
    if (slot >= q.w00) return;                                                       // b.hs
    CcsReadbackEntry& e = q.q08[(int32_t)slot];
    e.b00 = 0;
    e.q08 = model.self;
}

}  // namespace

uint32_t ccs_model_views_index(uint32_t F, const CcsViewsModel& model, const CcsView* views) {
    // 0x8009bd3c..0x8009bdd4
    uint32_t i = ((F & 0x48) == 0x48 && model.q048 == nullptr) ? 0x20 : 0;
    i |= (F >> 3 & 1) << 4;
    if ((F >> 3 & 1) && (model.q038->w02c >> 5 & 1) && (views->b002 & 1)) i |= 8;
    i |= (F & 1) << 2;
    i |= (F >> 1 & 1) << 1;
    i |= F >> 2 & 1;
    return i;
}

template <uint32_t Index>
uint32_t ccs_model_views(CcsViewsModel& model, const CcsView* views, int32_t count, CcsViewRecord* recs, CcsCalc* k,
                         uint32_t mask, uint64_t flags, int32_t a5, const CcsGlobals& g) {
    constexpr bool B0 = Index & 1, B1 = Index & 2, B2 = Index & 4, B3 = Index & 8, B4 = Index & 16, B5 = Index & 32;
    constexpr uint32_t group = Index & 31;
    const uint32_t F = (uint32_t)flags & 0xffff;                                     // w19

    // 0x8365d768..0x8365d7b8: the views to test
    int32_t idx[64];
    int32_t n = 0;
    if (count >= 1 && !(model.h010 >> 9 & 1)) {
        const CcsView* V = views;
        for (uint64_t i = 0; i != (uint32_t)count; i++, V++)
            if ((mask >> (V->h000 & 31)) & 1) idx[n++] = (int32_t)i;
    }

    const int32_t lodn = (F & 0x20) ? model.b017 : 1;                                // csinc ne
    const uint32_t g1 = hook_ccs_sphere_gate(model.o090);                             // 0x8365d7dc
    const uint32_t h12a = model.h012;
    const uint32_t g2 = hook_ccs_sphere_gate(model.o090);                             // 0x8365d7f4
    const uint32_t h12b = model.h012;
    CcsViewsInstanceSet* X = model.q048;                                                  // read once
    float copy[4] = {};                                                              // sp+0xb0 (zeroed)
    if (n - 1 < 0) {                                                                 // b.lt 0x8365df8c
        recs[0].q00 = nullptr;
        return mask;
    }
    [[maybe_unused]] const uint32_t gate2 = g2 & ((h12b & 8) >> 3);
    const uint32_t adjust = g1 & ((h12a & 4) >> 2);
    uint8_t base1b;                                                                  // [sp+0x44]
    if constexpr (B5 && B3) base1b = 0x18;
    else if constexpr (B5) base1b = 0x08;
    else if constexpr (B3) base1b = (F >> 8 & 1) ? 0x18 : 0;                         // sbfx, & 0x18
    else base1b = (uint8_t)((F >> 8 & 1) << 3);

    uint32_t result = mask;                                                          // sp+0x78
    int64_t cnt = 0;                                                                 // sp+0x80
    for (int64_t kk = 0; kk != n; kk++) {
        const CcsView& V = views[idx[kk]];                                           // 0x8365d878
        const CcsViewsModel38* m38 = model.q038;
        const uint32_t view = V.h000;
        const CcsCamera* C = V.q018[m38->b022];
        const float* sph = X ? model.q048->f08c : model.q060;                        // csel eq ([model+0x48] re-read)
        if (adjust) {                                                                // 0x8365d8ac
            std::memcpy(copy, sph, sizeof copy);
            sph = copy;
            CcsSphereHookArgs a;
            a.w00 = 2;
            a.q08 = &model;
            a.w20 = view;
            a.q28 = C;
            a.q30 = copy;
            hook_ccs_sphere_adjust(model.o090, a);
            m38 = model.q038;                                                        // 0x8365d8ec
        }
        CcsLodBlock* blocks = model.q040;                                            // 0x8365d8fc
        CcsViewRecord& R = recs[cnt];
        R.q00 = &V;
        R.q08 = m38;
        R.f28 = 0;                                                                   // w28 = 0 (the word)
        R.b2c = 0;
        R.w30 = 0;
        uint32_t w9 = view_bits(m38->b022);
        R.w24 = w9;
        const uint32_t w2c = m38->w02c;
        const uint32_t vw10 = V.w010;
        if ((m38->b024 >> 1 & 1) && (V.b002 >> 1 & 1)) {                             // 0x8365df48
            w9 |= 8;
            R.w24 = w9;
        }
        const uint32_t w10 = vw10 & w2c;
        if (w10 >> 5 & 1) {
            w9 = (m38->w02c & 0xf) << 5 | w9;                                        // ubfiz #5, #4
            R.w24 = w9;
        }
        if (w10 >> 4 & 1) {                                                          // 0x8365df3c
            w9 |= 0x200;
            R.w24 = w9;
        }
        R.b1a = 0;
        R.b18 = V.b003 & m38->b031;
        R.f1c = -3.40282347e+38f;                                                    // 0xff7fffff
        R.f20 = 1.0f;
        R.w10 = w9;
        R.w14 = 0xffffffffu;
        R.b1b = (uint8_t)(base1b | (w10 >> 5 & 1) << 6 | (V.b002 >> 3 & 1) << 5);

        // 0x8365d9a0..0x8365da04: the query objects lose the view's bit
        const uint32_t bit = 1u << (view & 31);
        if (hook_ccs_model_query_count(model.self) >= 1) {
            int32_t j = 0;
            do {
                CcsQueryObject* o = hook_ccs_model_query_object(model.self, j);
                j = j + 1;
                o->w24 &= ~bit;
                o->w28 &= ~bit;
            } while (j < hook_ccs_model_query_count(model.self));
        }
        CcsLodBlock& T = blocks[view];                                               // 0x8365da08
        bool keep;
        if (X) {
            // the instance set
            keep = false;
            if (X->h024 != 0) {                                                      // 0x8365da10
                const float* lo = X->f074;                                           // x19 = X+0x74
                const float* hi = X->f074 + 3;                                       // [sp+0x68] = X+0x80
                if constexpr (B4) {
                    if (gate2) {                                                     // 0x8365da24
                        float clo[3], chi[3];                                        // sp+0xa0, sp+0x90
                        std::memcpy(clo, lo, sizeof clo);
                        std::memcpy(chi, hi, sizeof chi);
                        CcsSphereHookArgs a;
                        a.w00 = 3;
                        a.q08 = &model;
                        a.w20 = view;
                        a.q28 = C;
                        a.q38 = clo;
                        a.q40 = chi;
                        hook_ccs_sphere_adjust(model.o090, a);                       // the copies are not read back
                    }
                    // 0x8365da8c..0x8365dba8: f_8356d490's operations inlined on the record's camera
                    const uint8_t b22 = R.q08->b022;
                    if (!cull_camera_aabb_test5(camera_of(R).box, lo, hi)) R.w10 = R.w10 & ~view_bits(b22);
                    if (R.w24 >> 3 & 1) {                                            // 0x8365df5c
                        if (!(cull_camera_aabb_test5(R.q00->q030->box, lo, hi) & 1)) R.w10 = R.w10 & 0xfffffff7u;
                    }
                }
                if constexpr (B3 && !B5) {                                           // 0x8365dbb4
                    if (!(lo[0] > hi[0]) && !(lo[1] > hi[1]) && !(lo[2] > hi[2]))
                        cull_cascade_mask_box(1.0f, R, k->kae0, X->f074, (uint32_t)a5);
                }
                T.r50.w08 = R.w10;                                                   // 0x8365dc08
                if (T.r50.w08 != 0 || (model.q038->b024 >> 2 & 1)) {
                    const uint32_t entry = group * 4 + (kk == 0 ? 2 : 0) + (kk == n - 1 ? 1 : 0);
                    const uint32_t r = hook_ccs_instance_cull(entry, model, R, count, k, F, a5);   // 0x8365dc60
                    keep = r & 1;
                }
            }
        } else {
            // the model sphere, 0x8365dd3c: the view depth and the screen size
            const CameraRecord& c = C->base;
            float z = std::fma(c.fa8[2][0], sph[0], c.fa8[2][1] * sph[1]);
            z = std::fma(c.fa8[2][2], sph[2], z);
            z = z + c.fa8[2][3];
            T.r50.f10 = z;                                                           // T+0x60
            float ps;
            if (z < 0.0f) ps = -(c.f1e0 * sph[3]) / z;                               // fnmul, fdiv
            else ps = 3.40282347e+38f;                                               // b.pl (>= 0 or unordered)
            T.r50.f0c = ps;                                                          // T+0x5c
            R.f28 = ps;
            R.f1c = z + sph[3];
            if constexpr (B4) cull_model_sphere_view_test(T.r50.f10, R, sph, F);    // 0x8365ddbc
            if constexpr (B3 && !B5)
                cull_cascade_mask_sphere(R.f28, R, k->kae0, sph, (uint32_t)a5);      // 0x8365ddd8
            T.r50.w08 = R.w10;                                                       // 0x8365dde0
            bool lod = T.r50.w08 != 0 || (model.q038->b024 >> 2 & 1);
            bool tail_and_cull = !lod;
            if (lod) {
                LodParams P;                                                         // fp-0x60
                P.q00 = T.q00;
                P.q08 = &C->base;
                P.q10 = sph;
                P.q18 = model.q088;
                P.w20 = view;
                P.w24 = R.w30;
                P.w28 = R.b2c;
                P.w2c = lodn;
                P.f30 = V.f008;
                P.q38 = model.unit;
                P.w40 = 0;
                instance_lod_choose(T.r50, P, g.lod);                                // 0x8365de2c
                R.w10 = T.r50.w08;
                if (R.w10 == 0 && !(model.q038->b024 >> 2 & 1)) tail_and_cull = true;
            }
            if (tail_and_cull) {
                query_tail<B0, B1>(model, T, view, count, g);                        // 0x8365de48
                keep = false;
            } else {
                if constexpr (B2) {                                                  // 0x8365de84
                    if (R.f1c < R.q00->f004) R.b1b = R.b1b | 2;                     // b.pl skips
                }
                request_readback(model, T, *k, view);
                query_tail<B0, B1>(model, T, view, count, g);                        // 0x8365df34
                keep = true;
            }
        }
        if (!keep) {                                                                 // 0x8365de5c
            result = result & ~bit;
            continue;
        }
        // 0x8365dc68: the record's finish
        if constexpr (B2 && B4) {
            if (model.q050 && (R.b1b >> 1 & 1)) model.q050->h012 = (uint16_t)(model.q050->h012 | 1u << (R.q00->h000 & 31));
        }
        const uint8_t lodv = T.r50.b14;                                              // T+0x64
        const CcsCamera& C2 = camera_of(R);
        const float t = (C2.base.f1c8 - R.f1c) * C2.f1e4;
        float f = t > 1.0f ? 1.0f : t;                                               // fcsel gt
        f = t < 0.0f ? 0.0f : f;                                                     // fcsel mi
        R.b1a = lodv;
        const int32_t want = (int32_t)R.q08->b023 + (int32_t)lodv;
        const int32_t last = (int32_t)model.b017 - 1;
        R.b19 = (uint8_t)(want < last ? want : last);                                // csel lt
        R.f20 = f;
        if ((R.w10 & view_bits(R.q08->b022)) == 0) R.w14 = 0x20000000;               // 0x8365dd2c
        if (!(R.w10 >> 3 & 1)) R.w14 = R.w14 & 0xdfffffffu;
        cnt = cnt + 1;
    }
    recs[(int32_t)cnt].q00 = nullptr;                                                // 0x8365df98
    return result;
}

namespace {

using Entry = uint32_t (*)(CcsViewsModel&, const CcsView*, int32_t, CcsViewRecord*, CcsCalc*, uint32_t, uint64_t, int32_t,
                           const CcsGlobals&);

template <uint32_t... I>
constexpr auto make_table(std::integer_sequence<uint32_t, I...>) {
    return std::array<Entry, sizeof...(I)>{&ccs_model_views<I>...};
}

constexpr auto kTable = make_table(std::make_integer_sequence<uint32_t, 64>{});   // 0x84c30038

}  // namespace

uint32_t ccs_model_views_call(uint32_t index, CcsViewsModel& model, const CcsView* views, int32_t count,
                              CcsViewRecord* recs, CcsCalc* k, uint32_t mask, uint64_t flags, int32_t a5,
                              const CcsGlobals& g) {
    return kTable[index & 63](model, views, count, recs, k, mask, flags, a5, g);
}

}  // namespace hr::port
