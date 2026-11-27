// Verified against 0x835c21b0 .. 0x835c236c, 0x835c2370 .. 0x835c2540, 0x835c2550 .. 0x835c2668 by line on 2026-11-27: 0 deviations fixed
// The cascade bits of a view record (header: hr/port/ccs_cascade_mask.h). Addresses as
// `work/re-scratch/p2/tools/dis.py 0x835c21b0 0x835c2540`.
#include "port/ccs_cascade_mask.h"

#include <cmath>

namespace hr::port {

namespace {

constexpr uint64_t kBoxDefault = 0x83565d60;      // adr at 0x835c2404
constexpr uint64_t kSphereDefault = 0x83565e40;   // adr at 0x835c2244

/// 0x835c2388..0x835c23f0 (box) / 0x835c21c8..0x835c2230 (sphere): the set and the skip mask
const CcsCascadeSet& cascade_set(const CcsViewRecord& r, const CcsCascadeCtx& k, uint32_t& mask, float s) {
    const uint32_t view = r.q00->h000;
    const CcsCascadeSet& S = k.q280[k.w278 > view ? view : 0];              // csel hi
    mask = (uint32_t)r.q08->w02c & 0xff;                                   // b[m38+0x2c]
    mask = mask ^ 0xff;
    const int32_t n = (int32_t)S.w250;
    if (n >= 1) {
        uint64_t i = 0;
        do {
            const uint32_t bit = (1u << (i & 31)) & 0xff;
            if ((mask & bit) == 0) {
                const float limit = k.f2a8[2 * i];
                if (s <= limit) mask = mask | bit;                           // b.ls
            }
            i = i + 1;
        } while ((uint64_t)S.w250 != i);
    }
    return S;
}

void store_bits(CcsViewRecord& r, uint32_t bits) {                         // ubfiz #5, #8; & 0xfffffe1f; orr
    r.w10 = (r.w10 & 0xfffffe1fu) | (bits & 0xff) << 5;
}

const CcsCascadePlanes& planes_of(const CcsCascadeSet& t, uint32_t c) {
    return t.q390[c < t.w388 ? c : 0];                                     // csel lo
}

}  // namespace

void cull_cascade_mask_box(float s, CcsViewRecord& r, const CcsCascadeCtx& k, const float box[6], uint32_t a4) {
    if (!(r.b1b >> 6 & 1)) return;                                         // 0x835c2370
    uint32_t mask;
    const CcsCascadeSet& S = cascade_set(r, k, mask, s);
    const CcsCascadeSet* self = S.this1c8;                                 // 0x835c23f4
    uint64_t fn = S.q1c0;
    if (S.q1c8 & 1) fn = hook_ccs_vtable_slot(self, fn);                   // 0x835c2510
    uint32_t bits;
    if (fn != kBoxDefault) {
        bits = hook_ccs_cascade_call(fn, self, box, a4, mask);             // 0x835c251c
    } else if ((int32_t)self->w250 < 1) {
        bits = 0;                                                          // 0x835c2500
    } else {
        const float* lo = box;
        const float* hi = box + 3;                                         // x14 = box + 0xc
        bits = 0;
        uint32_t c = 0;
        do {                                                               // 0x835c2440
            uint32_t bit = 1u << (c & 31);
            if ((bit & mask) == 0) {
                const CcsCascadePlanes& E = planes_of(*self, c);
                const int32_t n = (int32_t)E.w490;
                if (n >= 1) {
                    uint64_t j = 0;
                    for (;;) {                                             // 0x835c2470
                        const float* P = E.p494[j < 0x18 ? j : 0];
                        const float sx = P[0] > 0.0f ? lo[0] : hi[0];      // fcsel gt
                        const float* ys = P[1] > 0.0f ? lo : hi;           // csel gt
                        const float* zs = P[2] > 0.0f ? lo : hi;
                        const float t3 = P[1] * ys[1];
                        float d = std::fma(P[0], sx, t3);
                        d = std::fma(P[2], zs[2], d);
                        if (d > P[3]) {                                    // b.gt
                            bit = 0;
                            break;
                        }
                        j = j + 1;
                        if ((uint64_t)E.w490 == j) break;
                    }
                }
                bits = bit | bits;                                         // 0x835c24cc
            }
            c = c + 1;
        } while (c != self->w250);
    }
    store_bits(r, bits);                                                   // 0x835c24dc
}

void cull_cascade_mask_sphere(float s, CcsViewRecord& r, const CcsCascadeCtx& k, const float sph[4], uint32_t a4) {
    if (!(r.b1b >> 6 & 1)) return;                                         // 0x835c21b0
    uint32_t mask;
    const CcsCascadeSet& S = cascade_set(r, k, mask, s);
    const CcsCascadeSet* self = S.this1d8;                                 // 0x835c2234
    uint64_t fn = S.q1d0;
    if (S.q1d8 & 1) fn = hook_ccs_vtable_slot(self, fn);                   // 0x835c233c
    uint32_t bits;
    if (fn != kSphereDefault) {
        bits = hook_ccs_cascade_call(fn, self, sph, a4, mask);             // 0x835c2348
    } else if ((int32_t)self->w250 < 1 || sph[3] <= 0.0f) {
        bits = 0;                                                          // 0x835c232c (b.lt, b.ls)
    } else {
        const float x = sph[0], y = sph[1], z = sph[2], rad = sph[3];
        bits = 0;
        uint32_t c = 0;
        do {                                                               // 0x835c2288
            uint32_t bit = 1u << (c & 31);
            if ((bit & mask) == 0) {
                const CcsCascadePlanes& E = planes_of(*self, c);
                const int32_t n = (int32_t)E.w490;
                if (n >= 1) {
                    uint64_t j = 0;
                    for (;;) {                                             // 0x835c22b8
                        const float* P = E.p494[j < 0x18 ? j : 0];
                        const float t5 = y * P[1];
                        float d = std::fma(P[0], x, t5);
                        d = std::fma(P[2], z, d);
                        d = d - P[3];
                        if (rad < d) {                                     // b.mi
                            bit = 0;
                            break;
                        }
                        j = j + 1;
                        if ((uint64_t)E.w490 == j) break;
                    }
                }
                bits = bit | bits;                                         // 0x835c22f0
            }
            c = c + 1;
        } while (c != self->w250);
    }
    store_bits(r, bits);                                                   // 0x835c2300
}

void cull_cascade_mask_instance(float s, CcsViewRecord& r, const CcsCascadeCtx& k, const float sph[4]) {
    if (!(r.b1b >> 6 & 1)) return;                                         // 0x835c2550
    const uint32_t view = r.q00->h000;
    const CcsCascadeSet& S = k.q280[k.w278 > view ? view : 0];              // csel hi
    uint32_t bits = 0;
    const int32_t n = (int32_t)S.w250;
    const float rad = sph[3];
    if (n >= 1 && !(rad <= 0.0f)) {                                            // b.lt, b.ls (0x835c2664: none)
        const float x = sph[0], y = sph[1], z = sph[2];
        const uint32_t m = (uint32_t)r.q08->w02c & 0xff;                   // b[m38+0x2c]
        uint64_t c = 0;
        do {                                                               // 0x835c25b4
            uint32_t bit = 1u << (c & 31);
            if ((m & bit) != 0 && k.f2a8[2 * c] < s) {                     // tst / b.eq, fcmp limit, s / b.pl
                const CcsCascadePlanes& E = S.q390[c < S.w388 ? c : 0];    // csel lo
                const int32_t np = (int32_t)E.w490;
                if (np >= 1) {
                    uint64_t j = 0;
                    for (;;) {                                             // 0x835c25fc
                        const float* P = E.p494[j < 0x18 ? j : 0];
                        const float t6 = y * P[1];
                        float d = std::fma(P[0], x, t6);
                        d = std::fma(P[2], z, d);
                        d = d - P[3];
                        if (rad < d) {                                     // b.mi
                            bit = 0;
                            break;
                        }
                        j = j + 1;
                        if ((uint64_t)E.w490 == j) break;
                    }
                }
                bits = bit | bits;                                         // 0x835c263c
            }
            c = c + 1;
        } while (c != (uint64_t)S.w250);
    }
    r.w10 = (r.w10 & 0xfffffe1fu) | (bits & 0xff) << 5;                    // 0x835c264c
}

}  // namespace hr::port
