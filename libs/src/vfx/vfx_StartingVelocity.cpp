// The velocity a new particle starts with (StartingVelocityModule).
#include <algorithm>
#include <cmath>

#include "nn/util/util_Trigonometric.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/vfx/vfx_Emission.h"
#include "vfx_VectorEst.h"

namespace nn::vfx {
namespace {

constexpr f32 Epsilon = 1.1920929e-07f;
constexpr f32 TwoPi = 6.2831855f;

// The direction over its length by the refined estimate; a zero one stays as it is
nn::util::Float3 NormalizeDirection(const nn::util::Float3& v) {
    const f32 lengthSquared = CalcLengthSquared(v);
    if (lengthSquared == 0.0f) return v;
    const f32 inverse = nn::util::VectorReciprocalSqrt(lengthSquared);
    return {v.x * inverse, v.y * inverse, v.z * inverse};
}

// a × b lane by lane, the second product fused: fma(-a.zxy, b.yzx, a.yzx * b.zxy)
nn::util::Float3 Cross(const nn::util::Float3& a, const nn::util::Float3& b) {
    return {std::fma(-a.z, b.y, a.y * b.z), std::fma(-a.x, b.z, a.z * b.x), std::fma(-a.y, b.x, a.x * b.y)};
}

nn::util::Float3 Scale(f32 s, const nn::util::Float3& v) { return {s * v.x, s * v.y, s * v.z}; }

// A direction through the inverse of a matrix's axes (without an inverse: zero). The inverse's translation is a
// signed zero that the set's and the emitter's inverses make differently.
enum class InverseKind { Set, Emitter };
nn::util::Float3 TransformInverse(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& v,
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
        inverse[0] = Scale(r, Cross(row1, row2));
        inverse[1] = Scale(r, Cross(row2, row0));
        inverse[2] = Scale(r, Cross(row0, row1));
    }
    const auto lane = [&](f32 i0, f32 i1, f32 i2) {
        const f32 t = kind == InverseKind::Set ? std::fma(-0.0f, i2, std::fma(-0.0f, i1, i0 * -0.0f))
                                               : std::fma(-i2, 0.0f, std::fma(-i1, 0.0f, -i0 * 0.0f));
        return std::fma(i2, v.z, std::fma(i1, v.y, i0 * v.x)) + t;
    };
    return {lane(inverse[0].x, inverse[1].x, inverse[2].x), lane(inverse[0].y, inverse[1].y, inverse[2].y),
            lane(inverse[0].z, inverse[1].z, inverse[2].z)};
}

// The rotation that takes the y axis to a direction, of v
nn::util::Float3 RotateFromY(const nn::util::Float3& direction, const nn::util::Float3& v) {
    // the rotation's quaternion (y and z from the fused cross product of y and the direction)
    f32 x = 1.0f, y = 0.0f, z = 0.0f, w = 0.0f;   // half a turn, for the opposite direction
    const f32 onePlusCosine = 1.0f + direction.y;
    if (onePlusCosine > Epsilon) {
        const f32 length = std::sqrt(onePlusCosine + onePlusCosine);
        x = direction.z / length;
        y = std::fma(-0.0f, direction.x, 0.0f * direction.z) / length;
        z = std::fma(-1.0f, direction.x, 0.0f * direction.y) / length;
        w = length * 0.5f;
    }
    const nn::util::Float3 col0{1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + z * w), 2.0f * (x * z - y * w)};
    const nn::util::Float3 col1{2.0f * (x * y - z * w), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + x * w)};
    const nn::util::Float3 col2{2.0f * (x * z + y * w), 2.0f * (y * z - x * w), 1.0f - 2.0f * (x * x + y * y)};
    return {std::fma(col2.x, v.z, std::fma(col1.x, v.y, col0.x * v.x)) + 0.0f,
            std::fma(col2.y, v.z, std::fma(col1.y, v.y, col0.y * v.x)) + 0.0f,
            std::fma(col2.z, v.z, std::fma(col1.z, v.y, col0.z * v.x)) + 0.0f};
}

}  // namespace

// The direction in the emitter's space
nn::util::Float3 StartingVelocityModule::CalcDirection(const ParticleInitInfo& info) const {
    const nn::util::Float3 direction = NormalizeDirection(*m_pDirection);
    if (m_IsWorldDirection != 1) return direction;
    const nn::util::Float3 inSet = TransformInverse(info.pEmitterSet->GetMatrix(), direction, InverseKind::Set);
    return TransformInverse(info.pEmitter->CalcLocalMatrix(), inSet, InverseKind::Emitter);
}

bool StartingVelocityModule::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    const ParticleCpuSlot& slot = *particle.pCpuSlot;
    const f32 outward = *m_pOutwardSpeed * info.pEmitterSet->GetOutwardSpeedScale();
    nn::util::Float3 velocity = {slot.velocity.x * outward, slot.velocity.y * outward, slot.velocity.z * outward};

    if (const f32 speed = *m_pHorizontalSpeed; speed != 0.0f) {
        nn::util::Float3 away = {slot.position.x, 0.0f, slot.position.z};
        if (away.x * away.x + away.z * away.z <= Epsilon) {
            away.x = info.pRandom->GetF32Signed();
            away.z = info.pRandom->GetF32Signed();
        }
        away = NormalizeEst(away);
        velocity.x += away.x * speed;
        velocity.z += away.z * speed;
    }
    velocity.x = std::fma(slot.random0 * 2.0f - 1.0f, m_pSpread->x, velocity.x);
    velocity.y = std::fma(slot.random1 * 2.0f - 1.0f, m_pSpread->y, velocity.y);
    velocity.z = std::fma(slot.random2 * 2.0f - 1.0f, m_pSpread->z, velocity.z);

    nn::util::Float3 direction = CalcDirection(info);
    const f32 coneAngle = *m_pConeAngle;
    if (coneAngle != 0.0f) {
        const f32 minCosine = 1.0f - coneAngle / 90.0f;
        const f32 angle = info.pRandom->GetF32() * TwoPi;
        const f32 cosine = std::fma(info.pRandom->GetF32(), 1.0f - minCosine, minCosine);
        const f32 sine = std::sqrt(std::max(std::fma(-cosine, cosine, 1.0f), 0.0f));
        f32 angleSine, angleCosine;
        nn::util::VectorSinCosEst(&angleSine, &angleCosine, angle);
        direction = RotateFromY(direction, {angleCosine * sine, cosine, angleSine * sine});
        const f32 speed = *m_pDirectionalSpeed * info.pEmitterSet->GetDirectionalSpeedScale();
        velocity.x += direction.x * speed;
        velocity.y += direction.y * speed;
        velocity.z += direction.z * speed;
    } else {
        const f32 speed = *m_pDirectionalSpeed * info.pEmitterSet->GetDirectionalSpeedScale();
        velocity.x = std::fma(direction.x, speed, velocity.x);
        velocity.y = std::fma(direction.y, speed, velocity.y);
        velocity.z = std::fma(direction.z, speed, velocity.z);
    }

    const f32 scale = 1.0f - info.pRandom->GetF32() * *m_pRandomPercent / 100.0f;
    particle.SetFloat3(m_VelocityAttribute, {velocity.x * scale, velocity.y * scale, velocity.z * scale});
    return true;
}

}  // namespace nn::vfx
