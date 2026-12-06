// The velocity a new particle starts with (StartingVelocityModule).
#include <algorithm>
#include <cmath>

#include "nn/util/util_Trigonometric.h"
#include "nn/vfx/vfx_Emission.h"

namespace nn::vfx {
namespace {

constexpr f32 Epsilon = 1.1920929e-07f;
constexpr f32 TwoPi = 6.2831855f;

nn::util::Float3 Normalize(const nn::util::Float3& v) {
    const f32 length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (length == 0.0f) return v;
    return {v.x / length, v.y / length, v.z / length};
}

// A direction through the inverse of a matrix's axes; without an inverse: zero
nn::util::Float3 TransformInverse(const nn::util::MatrixColumnMajor4x3f& m, const nn::util::Float3& v) {
    const nn::util::Float4 &a = m.c[0], &b = m.c[1], &c = m.c[2];
    const nn::util::Float3 rows[3] = {
        {b.y * c.z - b.z * c.y, b.z * c.x - b.x * c.z, b.x * c.y - b.y * c.x},
        {c.y * a.z - c.z * a.y, c.z * a.x - c.x * a.z, c.x * a.y - c.y * a.x},
        {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x},
    };
    const f32 determinant = a.x * rows[0].x + a.y * rows[0].y + a.z * rows[0].z;
    const f32 scale = determinant != 0.0f ? 1.0f / determinant : 0.0f;
    nn::util::Float3 out;
    out.x = (rows[0].x * v.x + rows[0].y * v.y + rows[0].z * v.z) * scale;
    out.y = (rows[1].x * v.x + rows[1].y * v.y + rows[1].z * v.z) * scale;
    out.z = (rows[2].x * v.x + rows[2].y * v.y + rows[2].z * v.z) * scale;
    return out;
}

// The rotation that takes the y axis to a direction, of v
nn::util::Float3 RotateFromY(const nn::util::Float3& direction, const nn::util::Float3& v) {
    // the rotation's quaternion
    f32 x = 1.0f, y = 0.0f, z = 0.0f, w = 0.0f;   // half a turn, for the opposite direction
    const f32 onePlusCosine = 1.0f + direction.y;
    if (onePlusCosine > Epsilon) {
        const f32 length = std::sqrt(onePlusCosine + onePlusCosine);
        x = direction.z / length;
        z = -direction.x / length;
        w = length * 0.5f;
    }
    nn::util::Float3 out;
    out.x = v.x * (1.0f - 2.0f * (y * y + z * z)) + v.y * 2.0f * (x * y - z * w) + v.z * 2.0f * (x * z + y * w);
    out.y = v.x * 2.0f * (x * y + z * w) + v.y * (1.0f - 2.0f * (x * x + z * z)) + v.z * 2.0f * (y * z - x * w);
    out.z = v.x * 2.0f * (x * z - y * w) + v.y * 2.0f * (y * z + x * w) + v.z * (1.0f - 2.0f * (x * x + y * y));
    return out;
}

}  // namespace

// The direction in the emitter's space
nn::util::Float3 StartingVelocityModule::CalcDirection(const ParticleInitInfo& info) const {
    const nn::util::Float3 direction = Normalize(*m_pDirection);
    if (m_IsWorldDirection != 1) return direction;
    const nn::util::Float3 inSet = TransformInverse(info.pEmitterSet->GetMatrix(), direction);
    return TransformInverse(info.pEmitter->CalcLocalMatrix(), inSet);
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
        away = Normalize(away);
        velocity.x += away.x * speed;
        velocity.z += away.z * speed;
    }
    velocity.x += (slot.random0 * 2.0f - 1.0f) * m_pSpread->x;
    velocity.y += (slot.random1 * 2.0f - 1.0f) * m_pSpread->y;
    velocity.z += (slot.random2 * 2.0f - 1.0f) * m_pSpread->z;

    nn::util::Float3 direction = CalcDirection(info);
    const f32 coneAngle = *m_pConeAngle;
    if (coneAngle != 0.0f) {
        const f32 minCosine = 1.0f - coneAngle / 90.0f;
        const f32 angle = info.pRandom->GetF32() * TwoPi;
        const f32 cosine = minCosine + info.pRandom->GetF32() * (1.0f - minCosine);
        const f32 sine = std::sqrt(std::max(1.0f - cosine * cosine, 0.0f));
        f32 angleSine, angleCosine;
        nn::util::VectorSinCosEst(&angleSine, &angleCosine, angle);
        direction = RotateFromY(direction, {angleCosine * sine, cosine, angleSine * sine});
    }
    const f32 speed = *m_pDirectionalSpeed * info.pEmitterSet->GetDirectionalSpeedScale();
    velocity.x += direction.x * speed;
    velocity.y += direction.y * speed;
    velocity.z += direction.z * speed;

    const f32 scale = 1.0f - info.pRandom->GetF32() * *m_pRandomPercent / 100.0f;
    particle.SetFloat3(m_VelocityAttribute, {velocity.x * scale, velocity.y * scale, velocity.z * scale});
    return true;
}

}  // namespace nn::vfx
