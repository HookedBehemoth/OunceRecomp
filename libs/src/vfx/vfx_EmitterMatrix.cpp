
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Trigonometric.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

constexpr f32 DegreeToRadian = 0.017453292f;

// A column of m times (x, y, z), all four lanes: the first product, then the other two fused on
nn::util::Float4 CombineColumns(const nn::util::MatrixColumnMajor4x3f& m, f32 x, f32 y, f32 z) {
    const auto lane = [&](f32 a, f32 b, f32 c) { return nn::util::math::fma(c, z, nn::util::math::fma(b, y, a * x)); };
    return {lane(m.c[0].x, m.c[1].x, m.c[2].x), lane(m.c[0].y, m.c[1].y, m.c[2].y),
            lane(m.c[0].z, m.c[1].z, m.c[2].z), lane(m.c[0].w, m.c[1].w, m.c[2].w)};
}

// The rotation columns about x, y and z (radians in the lanes), each times its scale (f_812620e0's sign-vector
// products: the third lane of columns 1 and 2 adds the other x term times two zeros, so its sign can carry)
void CalcRotationColumns(nn::util::Float4* out, const nn::util::Float3& rotate, const f32 (&scale)[3]) {
    nn::util::Float3 sin, cos;
    nn::util::VectorSinCosEst(&sin, &cos, {rotate.x * DegreeToRadian, rotate.y * DegreeToRadian, rotate.z * DegreeToRadian});
    const f32 sx = sin.x, sy = sin.y, sz = sin.z, cx = cos.x, cy = cos.y, cz = cos.z;
    const nn::util::Float3 c0 = {cy * cz, cy * sz, sy * -1.0f};
    const nn::util::Float3 c1 = {sy * cz * sx + sz * cx * -1.0f, sy * sz * sx + cz * cx * 1.0f, cy * 1.0f * sx + cx * 0.0f * 0.0f};
    const nn::util::Float3 c2 = {sy * cz * cx + sz * sx * 1.0f, sy * sz * cx + cz * sx * -1.0f, cy * 1.0f * cx + sx * 0.0f * 0.0f};
    out[0] = {c0.x * scale[0], c0.y * scale[0], c0.z * scale[0], 0.0f};
    out[1] = {c1.x * scale[1], c1.y * scale[1], c1.z * scale[1], 0.0f};
    out[2] = {c2.x * scale[2], c2.y * scale[2], c2.z * scale[2], 0.0f};
}

}  // namespace

// The rotation about x, y and z (degrees), then the translation (f_812620e0's local part, without the scale)
nn::util::MatrixColumnMajor4x3f Emitter::CalcLocalUnitMatrix() const {
    const nn::util::Float3 translate = CalcTranslate();
    nn::util::MatrixColumnMajor4x3f unit;
    CalcRotationColumns(unit.c, CalcRotate(), {1.0f, 1.0f, 1.0f});
    unit.c[3] = {translate.x, translate.y, translate.z, 0.0f};
    return unit;
}

// The same, each axis times the emitter's scale
nn::util::MatrixColumnMajor4x3f Emitter::CalcLocalMatrix() const {
    const nn::util::Float3& scale = GetScale();
    const nn::util::Float3 translate = CalcTranslate();
    nn::util::MatrixColumnMajor4x3f local;
    CalcRotationColumns(local.c, CalcRotate(), {scale.x, scale.y, scale.z});
    local.c[3] = {translate.x, translate.y, translate.z, 0.0f};
    return local;
}

// f_812620e0. The emitter's position through the kept set matrix comes first (all lanes, fused); follow type All
// then puts the scaled rotation through it, the others take the rows the particle kept (PosOnly: at that position).
nn::util::MatrixColumnMajor4x3f Emitter::CalcParticleEmitterMatrix(const ParticleAccessor& particle) const {
    const nn::util::Float3 translate = CalcTranslate();
    nn::util::Float4 position = CombineColumns(m_SetMatrix, translate.x, translate.y, translate.z);
    position = {position.x + m_SetMatrix.c[3].x, position.y + m_SetMatrix.c[3].y, position.z + m_SetMatrix.c[3].z,
                position.w + m_SetMatrix.c[3].w};

    nn::util::MatrixColumnMajor4x3f matrix;
    const s32 followType = *m_pFollowType;
    if (followType == EmitterFollowType_All) {
        const nn::util::Float3& scale = GetScale();
        nn::util::Float4 local[3];
        CalcRotationColumns(local, CalcRotate(), {scale.x, scale.y, scale.z});
        for (s32 i = 0; i < 3; ++i) matrix.c[i] = CombineColumns(m_SetMatrix, local[i].x, local[i].y, local[i].z);
        matrix.c[3] = position;
        return matrix;
    }
    const ParticleAttributeBuffer& attributes = *particle.pAttributes;
    const u8* pRecord = attributes.pData + attributes.stride * static_cast<s64>(particle.index);
    const nn::util::Float4& row0 = *reinterpret_cast<const nn::util::Float4*>(pRecord + m_EmitterMatrixRow0Attribute.offset);
    const nn::util::Float4& row1 = *reinterpret_cast<const nn::util::Float4*>(pRecord + m_EmitterMatrixRow1Attribute.offset);
    const nn::util::Float4& row2 = *reinterpret_cast<const nn::util::Float4*>(pRecord + m_EmitterMatrixRow2Attribute.offset);
    const bool isPosOnly = followType == EmitterFollowType_PosOnly;
    matrix.c[0] = {row0.x, row1.x, row2.x, 0.0f};
    matrix.c[1] = {row0.y, row1.y, row2.y, 0.0f};
    matrix.c[2] = {row0.z, row1.z, row2.z, 0.0f};
    matrix.c[3] = isPosOnly ? nn::util::Float4{position.x, position.y, position.z, 0.0f}
                            : nn::util::Float4{row0.w, row1.w, row2.w, 0.0f};
    return matrix;
}

nn::util::MatrixColumnMajor4x3f Emitter::CalcParticleEmitterRotation(const ParticleAccessor& particle) const {
    nn::util::MatrixColumnMajor4x3f matrix = CalcParticleEmitterMatrix(particle);
    for (s32 i = 0; i < 3; ++i) {
        nn::util::Float4& axis = matrix.c[i];
        // the squares' sum as the engine adds them: (x² + z²) + (y² + w²)
        const f32 sum = (axis.x * axis.x + axis.z * axis.z) + (axis.y * axis.y + axis.w * axis.w);
        if (sum == 0.0f) {
            axis = {0.0f, 0.0f, 0.0f, 0.0f};
            continue;
        }
        const f32 inverseLength = nn::util::VectorReciprocalSqrt(sum);   // the estimate and two refinements
        axis = {axis.x * inverseLength, axis.y * inverseLength, axis.z * inverseLength, axis.w * inverseLength};
    }
    return matrix;
}

}  // namespace nn::vfx
