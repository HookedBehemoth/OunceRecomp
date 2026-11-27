// The sphere part of the per-shape cascade test (inline in cull_cpu_shapes 0x800a054c..0x800a069c); declared in
// cull/cascade_box.h. Its own unit so that hr links it without cull_cpu_shapes, and so that resolve_member_function
// stays an out-of-line call as it was there (object code identical to the cull_cpu_shapes copy: port_neutral_lc.py,
// work/re-scratch/p2/tu/csb_move/).
#include <cmath>
#include <cstdint>

#include "port/cull/cascade_box.h"

namespace hr::port::cull {

/// The sphere part of the per-shape cascade test (0x800a054c..0x800a069c, with the skip limits at 0x800a1c2c and the
/// class-function call at 0x800a3614): cascades outside T or with skip limit >= 1.0 are skipped, then the sphere goes
/// through the view's sun shadow's sphere class function, inlined when it is the default (the sphere against each
/// cascade's planes). Out of line for hr's use (here so that hr links it without cull_cpu_shapes); the engine has it
/// inline in cull_cpu_shapes.
[[gnu::noinline]] uint32_t cascade_sphere_bits(const ShadowContext& shadows, uint32_t view, uint32_t T,
                                               const float sph[4], uint32_t a5, uint64_t default_sphere_test) {
    const SunShadow& F = shadows.shadows[view < shadows.shadow_count ? view : 0];
    uint32_t skip = T ^ 0xff;                                              // eor w9, w20, #0xff
    const int32_t nc = F.cascade_count;
    if (nc >= 1)
        for (int64_t k = 0; k != (int64_t)(uint32_t)nc; k++) {             // 0x800a0584..0x800a05b0
            const uint32_t bit = (1u << (k & 31)) & 0xff;
            if (skip & bit) continue;
            if (shadows.cascade_skip_limit[k] >= 1.0f) skip |= bit;    // fcmp s0, s8; b.ge (0x800a1c2c)
        }
    const SunShadow* obj;
    const uint64_t fn = resolve_member_function(F, F.sphere_test_fn, F.sphere_test_adj, F.sphere_test_this,
                                                      F.sphere_test_vfn, obj);
    uint32_t res = 0;
    if (fn != default_sphere_test) {
        res = call_cascade_sphere_function(fn, *obj, sph, a5, skip);       // 0x800a3614
    } else if (obj->cascade_count >= 1 && !(sph[3] <= 0.0f)) {             // b.lt / b.ls (0x800a3498: 0)
        const float cx = sph[0], cy = sph[1], cz = sph[2], r = sph[3];
        const uint32_t m = (uint32_t)obj->cascade_count;
        for (uint32_t k = 0; k != m; k++) {                                // 0x800a0604..0x800a0690
            uint32_t bit = 1u << (k & 31);
            if (bit & skip) continue;
            const ShadowCascadePlanes& R = obj->cascade_planes[k < obj->planes_count ? k : 0];
            const int32_t np = R.plane_count;
            if (np >= 1)
                for (int64_t j = 0; j != (int64_t)(uint32_t)np; j++) {
                    const float* p = R.planes[j < 0x18 ? j : 0];
                    const float yy = cy * p[1];                            // fmul s5, s2, s5
                    const float d = std::fma(p[2], cz, std::fma(p[0], cx, yy)) - p[3];
                    if (r < d) {                                           // fcmp s0, s4; b.mi
                        bit = 0;
                        break;
                    }
                }
            res = bit | res;
        }
    }
    return res & 0xdf;                                                     // 0x800a0694
}

}  // namespace hr::port::cull
