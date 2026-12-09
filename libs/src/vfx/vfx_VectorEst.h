#pragma once

// The engine's vector normalisation: the refined reciprocal square root estimate, never 1 / sqrt
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_MathTypes.h"

namespace nn::vfx {

/// The squared length as the engine adds it: (x² + z²) + y²
inline f32 CalcLengthSquared(const nn::util::Float3& v) { return (v.x * v.x + v.z * v.z) + v.y * v.y; }

/// The vector over its length; +0 in every lane when the length is zero (a NaN passes through)
inline nn::util::Float3 NormalizeEst(const nn::util::Float3& v, f32 lengthSquared) {
    if (lengthSquared == 0.0f) return {0.0f, 0.0f, 0.0f};
    const f32 inverse = nn::util::VectorReciprocalSqrt(lengthSquared);
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}
inline nn::util::Float3 NormalizeEst(const nn::util::Float3& v) { return NormalizeEst(v, CalcLengthSquared(v)); }

}  // namespace nn::vfx
