// The per-cascade box test (header: hr/port/cascade_box_test.h).
#include "port/cascade_box_test.h"

#include <cmath>

namespace hr::port {

uint64_t ccs_shadow_class_fn(const CcsShadow& f, uint64_t fn, int64_t adj, const CcsShadow* adjusted, uint64_t vt,
                             const CcsShadow*& obj) {
    obj = adjusted ? adjusted : &f;                                        // add x8, x8, x11, asr #1
    if (adj & 1) return vt;                                                // tbnz w11, #0: ldr x11, [x8]; ldr x10, [x11, x10]
    return fn;
}

uint32_t cascade_box_test(const CcsShadowSet& a, float t, uint32_t view, const float box[6], uint32_t a3, uint32_t mask) {
    const uint32_t c = view < a.wd58 ? view : 0;                           // 0x836225ec..0x83622600 (csel lo)
    const CcsShadow& F = a.qd60[(int32_t)c];                               // smaddl x8, w8, w10, x9
    uint32_t skip = 0xffu & ~mask;                                         // bic w9, w9 (0xff), w4
    const int32_t n = F.w250;
    if (n >= 1) {                                                          // 0x8362260c..0x8362264c
        for (int64_t k = 0; k < (int64_t)(uint32_t)n; k++) {
            const uint32_t bit = (1u << (k & 31)) & 0xff;
            if (skip & bit) continue;
            if (t <= a.fd88[k]) skip |= bit;                               // fcmp s0, s1; b.ls (0x83622740)
        }
    }
    const CcsShadow* obj;                                                  // 0x83622650..0x83622668
    const uint64_t fn = ccs_shadow_class_fn(F, F.q1c0, F.q1c8, F.adj1c8, F.vt1c0, obj);
    if (fn != 0x83565d60u) return hook_cascade_box_fn(fn, *obj, box, a3, skip);   // 0x83622754
    const int32_t m = obj->w250;                                           // 0x8362266c
    if (m < 1) return 0;                                                   // 0x83622770
    const float* lo = box;                                                 // x2
    const float* hi = box + 3;                                             // x13 (box+0xc)
    uint32_t res = 0;                                                      // w0
    for (uint32_t k = 0; k != (uint32_t)m; k++) {                          // 0x8362269c..0x8362272c
        uint32_t bit = 1u << (k & 31);
        if (bit & skip) continue;
        const uint32_t kk = k < obj->w388 ? k : 0;                         // csel lo
        const CcsCascadeRecord& R = obj->q390[kk];
        const int32_t np = R.w490;
        if (np >= 1) {
            for (int64_t j = 0; j < (int64_t)(uint32_t)np; j++) {          // 0x836226cc..0x8362271c
                const float* p = R.f494[j < 0x18 ? j : 0];                 // csel x4, x3, x1, lo
                const float nx = p[0], ny = p[1], nz = p[2], d = p[3];
                const float x = nx > 0.0f ? lo[0] : hi[0];                 // fcsel s4, s1, s0, gt
                const float* py = ny > 0.0f ? lo : hi;                     // csel x5, x2, x13, gt
                const float* pz = nz > 0.0f ? lo : hi;                     // csel x4, x2, x13, gt
                const float y = py[1], z = pz[2];
                const float yy = ny * y;                                   // fmul s3, s3, s5
                const float s = std::fma(nz, z, std::fma(nx, x, yy));      // fmadd s2, s2, s4, s3; fmadd s2, s6, s5, s2
                if (s > d) {                                               // fcmp s2, s7; b.gt (0x83622738)
                    bit = 0;
                    break;
                }
            }
        }
        res = bit | res;                                                   // 0x83622720
    }
    return res;
}

}  // namespace hr::port
