// Verified against 0x80732f40 .. 0x80733108 by line on 2026-11-27: 0 deviations fixed
// The sun shadow's cascade ranges (sun_shadow_cascade_ranges 0x80732f40); the overview is in
// shadow/sun_shadow_cascade_ranges.h. Exactness: the near / far sums keep the engine's operands (split + margin,
// split - margin, through a64_arith.h for the NaN results (fixed 2026-11-27: they were host + / -); the zero
// margin is +0.0, movi), the compares are integer ones (signed csinc gt / csel lt, b.lt;
// unsigned hs for the record index).
#include "port/shadow/sun_shadow_cascade_ranges.h"

#include "port/math/a64_arith.h"

namespace hr::port::shadow {

/// Phases: the cascade count clamp (0x80732f60..0x80732f7c); the cascade records' setup, cascade 0 into record 0
/// always and cascade k >= 1 into record k (record 0 when k is at or past the record count), none when F has no
/// record (0x80732f80..0x80733040); then the class functions by the bounding calc type (0x80733044..0x80733104).
void sun_shadow_cascade_ranges(SunShadowView& f, const void* a1, const void* a2) {
    int32_t n = f.cascade_count;
    n = n > 1 ? n : 1;                                                     // csinc w8, w8, wzr, gt
    const int32_t records = (int32_t)f.record_count;
    n = n < records ? n : records;                                         // csel lt
    f.cascade_count = n;
    if (records >= 1) {                                                    // b.lt B6
        // cascade 0: [split 0, split 1 + margin 0], no margin when it is the only cascade (subs w23, w24, #1; b.eq)
        const float near0 = f.cascade_near[0];
        const float split1 = f.cascade_near[1];                            // ldp s0, s1, [x8]
        const float margin0 = n - 1 == 0 ? 0.0f : f.near_far_margin[0];
        const float far0 = a64::fadd(split1, margin0);                               // fadd s1, s1, s2
        sun_shadow_cascade_setup(near0, far0, f.same_point_epsilon, f.records, f.fit_state, a1, a2);   // 0x80732fc4
        if (n != 1) {
            // cascade k + 1 for k = 0 .. n - 2 (0x80732fe4..0x80733040; F's fields re-read per cascade)
            const uint64_t last = (uint64_t)(uint32_t)(n - 1) - 1;         // x23 (n - 2)
            const uint64_t count = (uint64_t)(uint32_t)n - 1;              // x24 (n - 1)
            uint64_t k = 0;
            do {
                const uint64_t next = k + 1;                               // x26
                const uint64_t r = next >= (uint64_t)f.record_count ? 0 : k + 1;   // csinc x9, xzr, x8, hs
                CascadeFitRecord* record = f.records + r;                  // madd x0, x9, #0x628, [F+0x390]
                const float* splits = f.cascade_near + k;
                const float* margins = f.near_far_margin + k;
                const float margin = margins[1];
                const float near_k = a64::fsub(splits[1], margin);                   // fsub s0, s0, s1
                const float far_margin = last == k ? 0.0f : margin;        // fcsel s1, s8 (+0.0), s1, eq
                const float far_k = a64::fadd(splits[2], far_margin);                // fadd s1, s2, s1
                sun_shadow_cascade_setup(near_k, far_k, f.same_point_epsilon, record, f.fit_state, a1, a2);
                k = next;
            } while (count != k);
        }
    }
    // 0x80733044..0x80733104: the class functions (each with a zero adjustment: stp x8, xzr)
    uint64_t box = 0, sphere = 0;
    switch (f.bounding_calc_type) {
    case BoundingCalcType::kPlanesOnly:
        box = kBoxTestPlanes, sphere = kSphereTestPlanes;
        break;
    case BoundingCalcType::kType0:
        box = kBoxTestType0, sphere = kSphereTestType0;
        break;
    case BoundingCalcType::kType1:
        if (f.unk_1528 == 1) box = kBoxTestType1Alt, sphere = kSphereTestType1Alt;
        else box = kBoxTestType1, sphere = kSphereTestType1;
        break;
    default:
        box = kBoxTestAll, sphere = kSphereTestAll;
        break;
    }
    f.box_test_fn = box;
    f.box_test_adj = 0;
    f.sphere_test_fn = sphere;
    f.sphere_test_adj = 0;
}

}  // namespace hr::port::shadow
