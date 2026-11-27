// Verified against model_lod_table_write 0x80516d50..0x80516efc by line on 2026-11-27: 0 deviations fixed
// model_lod_table_write; the overview is in model/lod_table_write.h. Exactness: every fcsel keeps its NaN rule (mi:
// not taken on NaN, so a NaN R takes R in the size term; gt: a NaN size takes r + b; pl: a NaN ramp difference takes
// the fma); every float operation is math/a64_arith.h's A64 instruction in the code's operand order (a NaN result is
// A64's: the operand's NaN quieted, or the default NaN 0x7fc00000); D == 1 is an fcmp eq (NaN computes 1 / (D - 1)).
// k is the LOD byte plus the sign of flags << 9 (asr #31), compared signed.
#include "port/model/lod_table_write.h"

#include <cmath>

#include "port/math/a64_arith.h"
#include "port/model/setup_hooks.h"

namespace hr::port::model {

using a64::fadd;
using a64::fdiv;
using a64::fmadd;
using a64::fmul;
using a64::fsub;

void model_lod_table_write(const LodManagerParams& m, ModelUnitSetup& unit, UnitInfoLod& q) {
    // -- 0x80516d68..0x80516d88
    const uint32_t flags = q.flags;
    if (((flags & 0x3fffffffu) & 0xe0000001u) != 1u) return;              // and; and; cmp #1; b.ne
    float d;
    if (((flags >> LodInfoFlag::kLodTableRampBit) & 1u) == 0) {           // tbnz w9, #5
        // -- 0x80516d8c..0x80516de8, 0x80516eac..0x80516ec8: a (s0) and b (s1)
        float b = m.lod_offset;                                           // s1 = M+0x17c
        const int32_t k = int32_t(unit.lod_count) + (int32_t(flags << 9) >> 31);   // add w9, w10, w9, asr #31
        float a;
        if (k < kLodCountScaled) {
            a = 1.0f;                                                     // fmov s0, #1.0
        } else {
            a = m.lod_scale;                                              // s0 = M+0x180
            if (k != kLodCountScaled) {
                const float half = fmul(b, 0.5f);                              // fmul s2, s1, s2
                a = fmul(a, kLodScaleMany);                                   // fmul s0, s0, s3
                if (m.lod_offset_mode != 1) {
                    b = half;
                } else if (q.env_lod_mode == 1) {
                    b = fmul(b, kLodOffsetType1);
                } else {
                    const float x = fmul(b, kLodOffsetType2);                 // fmul s1, s1, s3
                    b = q.env_lod_mode == 2 ? x : half;                   // fcsel eq
                }
            }
        }
        // -- 0x80516dec..0x80516e1c
        const float big_r = q.display_radius;                             // s3 = Q+0x20
        const float r = q.half_diagonal;                                  // s2 = Q+0x24
        const float near = fadd(r, b);                                        // fadd s1, s2, s1
        float term = fmul(r, r);                                              // fmul s2, s2, s2
        const float radius = m.lod_far < big_r ? m.lod_far : big_r;       // fcmp s4, s3; fcsel mi
        term = fmul(term, m.lod_area_scale);                                  // fmul s2, s2, s4
        term = fmadd(radius, m.lod_radius_scale, term);               // fmadd s2, s3, s4, s2
        const float size = fmul(term, a);                                     // fmul s0, s2, s0
        d = size > near ? size : near;                                    // fcmp; fcsel gt
    } else {
        // -- 0x80516ecc..0x80516ef8
        const float start = fadd(q.half_diagonal, m.lod_far);                 // fadd s0, s1, s0
        const float big_r = q.display_radius;                             // s2
        const float end = big_r < m.lod_ramp_limit ? big_r : m.lod_ramp_limit;   // fcmp s2, s1; fcsel mi
        const float diff = fsub(end, start);                                  // fsub s2, s1, s0
        const float scaled = fmul(end, m.lod_ramp);                           // fmul s1, s1, s3
        const float ramp = fmadd(diff, m.lod_ramp, start);            // fmadd s0, s2, s3, s0
        d = !(diff < 0.0f) ? ramp : scaled;                               // fcmp #0.0; fcsel pl
    }

    // -- 0x80516e20..0x80516e3c
    q.lod_distance = d;                                                   // str s8 [Q+0x34]
    float e = 1.0f;
    if (!(d == 1.0f)) e = fdiv(1.0f, fadd(d, -1.0f));                            // b.eq; fadd; fdiv

    // -- 0x80516e40..0x80516e94: every view's table
    if (model_view_count(unit) >= 1) {                                    // blr +0x228; b.lt
        int64_t v = 0;
        do {
            UnitViewTable& t = unit.view_tables[v];                       // [x19+0x40] re-read
            v++;
            t.lod_step_scale = e;                                         // str s9 [+8]
            t.lod_distance = d;                                           // str s8 [+0]
            t.unk_4 = 1.0f;                                               // str w22 [+4]
        } while (v < int64_t(model_view_count(unit)));                    // cmp x21, w0, sxtw; b.lt
    }
}

}  // namespace hr::port::model
