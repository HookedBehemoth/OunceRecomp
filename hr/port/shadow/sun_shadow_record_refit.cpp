// UNVERIFIED. f_807318b0 (sun_shadow_record_refit); see the header.
#include "port/shadow/sun_shadow_record_refit.h"

#include <bit>

#include "port/math/a64_fused.h"
#include "port/shadow/cascade_planes_build.h"
#include "port/shadow/sun_shadow_cascade_setup.h"

namespace hr::port::shadow {

using namespace a64;

void sun_shadow_record_refit(CascadeFitRecord& r) {
    if (r.fit_type != 1) return;                                                  // ldrb w8, [x0, #0x614]; b.ne B5
    sun_shadow_lispsm_fit(r, r.camera_view, 1, &kLispsmFitArg, 0.0f, 0.0f);       // 0x807318f4
    // B1..B3, B6: L = unit(-(R+0x178, R+0x17c, R+0x180)) (s8, s4, s5)
    const float y = r.light_view[9], x = r.light_view[8], z = r.light_view[10];  // s1, s2, s0
    float light[3] = {0.0f, 0.0f, 0.0f};                                          // movi d8 / d4 / d5
    const float len = fsqrt(fmadd(z, z, fmadd(x, x, fmul(y, y))));
    if (len <= std::bit_cast<float>(kLightDirEpsilonBits)) {                      // b.ls B4
    } else if (len == std::bit_cast<float>(0x7f800000u)) {                        // B6
        const float k = std::bit_cast<float>(kLightDirRescaleBits);
        const float y2 = fmul(y, k), x2 = fmul(x, k), z2 = fmul(z, k);
        const float rl = fdiv(1.0f, fsqrt(fmadd(z2, z2, fmadd(x2, x2, fmul(y2, y2)))));
        light[0] = fmul(x2, rl), light[1] = fmul(y2, rl), light[2] = fmul(z2, rl);
    } else {                                                                      // B3
        const float rl = fdiv(1.0f, len);
        light[0] = fmul(rl, fneg(x)), light[1] = fmul(rl, fneg(y)), light[2] = fmul(rl, fneg(z));
    }
    cascade_planes_build(r.planes, r.planes_view, r.planes_proj, light, 0, -1.0f, 1.0f);   // B4
}

}  // namespace hr::port::shadow
