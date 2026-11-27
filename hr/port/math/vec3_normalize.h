// UNVERIFIED (the listing read by line on 2026-11-27; covered through tests/sun_shadow_view_update, which runs it
// as the image's code). math_vec3_normalize 0x8002b0a0 (46 instructions, whole): v / |v| in place.
// |v| = fsqrt(fmadd(z, z, fmadd(y, y, x · x))); at or below 9.09e-14 (g_83e604ac; b.ls, so a NaN length goes on) v = 0
// and 0 is returned; an infinite length rescales v by 3.13e-20 (g_83e60ccc) first and returns the rescaled length times
// 3.2e19 (g_83e610e0); then v = (1 / |v|) · v (the reciprocal first in each fmul). Reads no game state.
// local_shadow_sources.cpp has its own copy (normalise_8002b0a0, the length not returned).
#pragma once

#include <bit>

#include "port/math/a64_arith.h"

namespace hr::port::math {

inline float math_vec3_normalize(float v[3]) {
    using namespace hr::port::a64;
    float x = v[0], y = v[1], z = v[2];
    float len = fsqrt(fmadd(z, z, fmadd(y, y, fmul(x, x))));
    if (len <= std::bit_cast<float>(0x29cccccdu)) {           // b.ls B3
        v[0] = v[1] = v[2] = 0.0f;
        return 0.0f;
    }
    float ret = len;
    if (len == std::bit_cast<float>(0x7f800000u)) {           // B4
        const float k = std::bit_cast<float>(0x1f13cd3bu);
        x = fmul(x, k), y = fmul(y, k), z = fmul(z, k);
        len = fsqrt(fmadd(z, z, fmadd(y, y, fmul(x, x))));
        ret = fmul(len, std::bit_cast<float>(0x5fddb3d6u));
    }
    const float inv = fdiv(1.0f, len);
    v[0] = fmul(inv, x), v[1] = fmul(inv, y), v[2] = fmul(inv, z);
    return ret;
}

}  // namespace hr::port::math
