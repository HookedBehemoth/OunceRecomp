// The per-cascade box test (cascade_box_test 0x836225e0); the overview is in cull/cascade_box.h. Exactness: the two
// fmadd keep the engine's nesting, the compares their NaN rule (b.ls ordered, fcsel gt / b.gt false on NaN).
#include "port/cull/cascade_box.h"

#include <cmath>

namespace hr::port::cull {

uint64_t resolve_member_function(const SunShadow& f, uint64_t fn, int64_t adj, const SunShadow* adjusted, uint64_t vt,
                                 const SunShadow*& obj) {
    obj = adjusted ? adjusted : &f;                                        // add x8, x8, x11, asr #1
    if (adj & 1) return vt;                                                // tbnz w11, #0: ldr x11, [x8]; ldr x10, [x11, x10]
    return fn;
}

/// Phases: the skip mask (the cascades the caller did not ask for, plus each cascade whose skip limit is at or above
/// t); the pointer-to-member resolution, a non-default test answering through the hook; then the default test, per
/// cascade not skipped, the box's n-vertex against each of its planes, a cascade whose planes all pass setting its bit.
uint32_t cascade_box_test(const ShadowContext& a, float t, uint32_t view, const float box[6], uint32_t a3,
                          uint32_t mask) {
    const uint32_t c = view < a.shadow_count ? view : 0;                   // 0x836225ec..0x83622600 (csel lo)
    const SunShadow& F = a.shadows[(int32_t)c];                            // smaddl x8, w8, w10, x9
    uint32_t skip = 0xffu & ~mask;                                         // bic w9, w9 (0xff), w4
    const int32_t n = F.cascade_count;
    if (n >= 1) {                                                          // 0x8362260c..0x8362264c
        for (int64_t k = 0; k < (int64_t)(uint32_t)n; k++) {
            const uint32_t bit = (1u << (k & 31)) & 0xff;
            if (skip & bit) continue;
            if (t <= a.cascade_skip_limit[k]) skip |= bit;                 // fcmp s0, s1; b.ls (0x83622740)
        }
    }
    const SunShadow* obj;                                                  // 0x83622650..0x83622668
    const uint64_t fn = resolve_member_function(F, F.box_test_fn, F.box_test_adj, F.box_test_this, F.box_test_vfn, obj);
    if (fn != kDefaultCascadeBoxTest) return call_cascade_box_function(fn, *obj, box, a3, skip);   // 0x83622754
    // 0x8362266c..0x8362272c: the default test
    const int32_t m = obj->cascade_count;
    if (m < 1) return 0;                                                   // 0x83622770
    const float* lo = box;                                                 // x2
    const float* hi = box + 3;                                             // x13 (box+0xc)
    uint32_t res = 0;
    for (uint32_t k = 0; k != (uint32_t)m; k++) {
        uint32_t bit = 1u << (k & 31);
        if (bit & skip) continue;
        const uint32_t kk = k < obj->planes_count ? k : 0;                 // csel lo
        const ShadowCascadePlanes& R = obj->cascade_planes[kk];
        const int32_t np = R.plane_count;
        if (np >= 1) {
            for (int64_t j = 0; j < (int64_t)(uint32_t)np; j++) {          // 0x836226cc..0x8362271c
                const float* p = R.planes[j < 0x18 ? j : 0];               // csel x4, x3, x1, lo
                const float nx = p[0], ny = p[1], nz = p[2], d = p[3];
                const float x = nx > 0.0f ? lo[0] : hi[0];                 // fcsel s4, s1, s0, gt
                const float* py = ny > 0.0f ? lo : hi;                     // csel x5, x2, x13, gt
                const float* pz = nz > 0.0f ? lo : hi;                     // csel x4, x2, x13, gt
                const float y = py[1], z = pz[2];
                const float yy = ny * y;                                   // fmul s3, s3, s5
                const float s = std::fma(nz, z, std::fma(nx, x, yy));      // fmadd; fmadd
                if (s > d) {                                               // b.gt (0x83622738): outside this plane
                    bit = 0;
                    break;
                }
            }
        }
        res = bit | res;                                                   // 0x83622720
    }
    return res;
}

}  // namespace hr::port::cull
