// The velocity a new particle starts with (StartingVelocityModule).

#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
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

// The rotation that takes the y axis to a direction, of v
nn::util::Float3 RotateFromY(const nn::util::Float3& direction, const nn::util::Float3& v) {
    // the rotation's quaternion (y and z from the fused cross product of y and the direction)
    f32 x = 1.0f, y = 0.0f, z = 0.0f, w = 0.0f;   // half a turn, for the opposite direction
    const f32 onePlusCosine = 1.0f + direction.y;
    if (onePlusCosine > Epsilon) {
        const f32 length = nn::util::math::sqrt(onePlusCosine + onePlusCosine);
        x = direction.z / length;
        y = nn::util::math::fma(-0.0f, direction.x, 0.0f * direction.z) / length;
        z = nn::util::math::fma(-1.0f, direction.x, 0.0f * direction.y) / length;
        w = length * 0.5f;
    }
    const nn::util::Float3 col0{1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + z * w), 2.0f * (x * z - y * w)};
    const nn::util::Float3 col1{2.0f * (x * y - z * w), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + x * w)};
    const nn::util::Float3 col2{2.0f * (x * z + y * w), 2.0f * (y * z - x * w), 1.0f - 2.0f * (x * x + y * y)};
    return {nn::util::math::fma(col2.x, v.z, nn::util::math::fma(col1.x, v.y, col0.x * v.x)) + 0.0f,
            nn::util::math::fma(col2.y, v.z, nn::util::math::fma(col1.y, v.y, col0.y * v.x)) + 0.0f,
            nn::util::math::fma(col2.z, v.z, nn::util::math::fma(col1.z, v.y, col0.z * v.x)) + 0.0f};
}

}  // namespace

// The direction in the emitter's space
nn::util::Float3 StartingVelocityModule::CalcDirection(const ParticleInitInfo& info) const {
    const nn::util::Float3 direction = NormalizeDirection(*m_pDirection);
    if (m_IsWorldDirection != 1) return direction;
    return TransformDirectionIntoEmitter(info.pEmitterSet->GetMatrix(), info.pEmitter->CalcLocalMatrix(), direction);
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
    velocity.x = nn::util::math::fma(slot.random0 * 2.0f - 1.0f, m_pSpread->x, velocity.x);
    velocity.y = nn::util::math::fma(slot.random1 * 2.0f - 1.0f, m_pSpread->y, velocity.y);
    velocity.z = nn::util::math::fma(slot.random2 * 2.0f - 1.0f, m_pSpread->z, velocity.z);

    nn::util::Float3 direction = CalcDirection(info);
    const f32 coneAngle = *m_pConeAngle;
    if (coneAngle != 0.0f) {
        const f32 minCosine = 1.0f - coneAngle / 90.0f;
        const f32 angle = info.pRandom->GetF32() * TwoPi;
        const f32 cosine = nn::util::math::fma(info.pRandom->GetF32(), 1.0f - minCosine, minCosine);
        const f32 sine = nn::util::math::sqrt(nn::util::Max(nn::util::math::fma(-cosine, cosine, 1.0f), 0.0f));
        f32 angleSine, angleCosine;
        nn::util::VectorSinCosEst(&angleSine, &angleCosine, angle);
        direction = RotateFromY(direction, {angleCosine * sine, cosine, angleSine * sine});
        const f32 speed = *m_pDirectionalSpeed * info.pEmitterSet->GetDirectionalSpeedScale();
        velocity.x += direction.x * speed;
        velocity.y += direction.y * speed;
        velocity.z += direction.z * speed;
    } else {
        const f32 speed = *m_pDirectionalSpeed * info.pEmitterSet->GetDirectionalSpeedScale();
        velocity.x = nn::util::math::fma(direction.x, speed, velocity.x);
        velocity.y = nn::util::math::fma(direction.y, speed, velocity.y);
        velocity.z = nn::util::math::fma(direction.z, speed, velocity.z);
    }

    const f32 scale = 1.0f - info.pRandom->GetF32() * *m_pRandomPercent / 100.0f;
    particle.SetFloat3(m_VelocityAttribute, {velocity.x * scale, velocity.y * scale, velocity.z * scale});
    return true;
}

}  // namespace nn::vfx
