#pragma once

// The engine's vector normalisation: the refined reciprocal square root estimate, never 1 / sqrt

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_Matrix.h"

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

// a × b lane by lane, the second product fused: fma(-a.zxy, b.yzx, a.yzx * b.zxy)
inline nn::util::Float3 CrossFused(const nn::util::Float3& a, const nn::util::Float3& b) {
    return {nn::util::math::fma(-a.z, b.y, a.y * b.z), nn::util::math::fma(-a.x, b.z, a.z * b.x), nn::util::math::fma(-a.y, b.x, a.x * b.y)};
}

inline nn::util::Float3 ScaleBy(f32 s, const nn::util::Float3& v) { return {s * v.x, s * v.y, s * v.z}; }

// A direction through the inverse of a matrix's axes (without an inverse: zero). The inverse's translation is a
// signed zero that the set's and the emitter's inverses make differently.
enum class InverseKind { Set, Emitter };
inline nn::util::Float3 TransformInverse(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& v,
                                         InverseKind kind) {
    const nn::util::Float4 &c0 = m.c[0], &c1 = m.c[1], &c2 = m.c[2];
    const f32 a[3] = {c0.x, c0.y, c0.z}, b[3] = {c1.x, c1.y, c1.z}, c[3] = {c2.x, c2.y, c2.z};
    f32 terms[3];
    for (s32 i = 0; i < 3; ++i) {
        const s32 j = (i + 1) % 3, k = (i + 2) % 3;
        terms[i] = (a[i] * b[j]) * c[k] - (a[i] * b[k]) * c[j];
    }
    const f32 determinant = (terms[0] + terms[1]) + terms[2];
    nn::util::Float3 inverse[3] = {};
    if (determinant != 0.0f) {
        const f32 r = nn::util::VectorReciprocal(determinant);
        const nn::util::Float3 row0{c0.x, c1.x, c2.x}, row1{c0.y, c1.y, c2.y}, row2{c0.z, c1.z, c2.z};
        inverse[0] = ScaleBy(r, CrossFused(row1, row2));
        inverse[1] = ScaleBy(r, CrossFused(row2, row0));
        inverse[2] = ScaleBy(r, CrossFused(row0, row1));
    }
    const auto lane = [&](f32 i0, f32 i1, f32 i2) {
        const f32 t = kind == InverseKind::Set ? nn::util::math::fma(-0.0f, i2, nn::util::math::fma(-0.0f, i1, i0 * -0.0f))
                                               : nn::util::math::fma(-i2, 0.0f, nn::util::math::fma(-i1, 0.0f, -i0 * 0.0f));
        return nn::util::math::fma(i2, v.z, nn::util::math::fma(i1, v.y, i0 * v.x)) + t;
    };
    return {lane(inverse[0].x, inverse[1].x, inverse[2].x), lane(inverse[0].y, inverse[1].y, inverse[2].y),
            lane(inverse[0].z, inverse[1].z, inverse[2].z)};
}

/// A world direction into the emitter's space: through the set matrix's inverse, then the emitter's local matrix's
/// (StartingVelocity f_8127a980, Vfx2Physics f_81281850)
inline nn::util::Float3 TransformDirectionIntoEmitter(const nn::util::MatrixColumnMajor4x3f& setMatrix,
                                                      const nn::util::MatrixColumnMajor4x3f& localMatrix,
                                                      const nn::util::Float3& v) {
    return TransformInverse(localMatrix, TransformInverse(setMatrix, v, InverseKind::Set), InverseKind::Emitter);
}

}  // namespace nn::vfx
