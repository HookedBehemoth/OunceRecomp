#pragma once

#include <limits>

#include "nn/types.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MathTypes.h"

namespace sead {

/// The vector at unit length; zero for (almost) no length
inline nn::util::Float3 NormalizeVector(nn::util::Float3 v) {
    f32 length = nn::util::math::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.x, v.x, v.y * v.y)));
    if (length <= 9.094947e-14f) return {0.0f, 0.0f, 0.0f};
    if (length == std::numeric_limits<f32>::infinity()) {
        // (too long for the squares: scaled down first)
        constexpr f32 kRescale = 3.1298223e-20f;
        v = {v.x * kRescale, v.y * kRescale, v.z * kRescale};
        length = nn::util::math::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.x, v.x, v.y * v.y)));
    }
    const f32 inverse = 1.0f / length;
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}

}  // namespace sead
