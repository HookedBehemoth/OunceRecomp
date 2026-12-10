// What the particle renderer sets in a new particle.

#include "nn/util/util_Math.h"
#include "nn/vfx/vfx_Emission.h"

namespace nn::vfx {

namespace {

constexpr f32 UniformDifference = 1.1920929e-07f;

}  // namespace

// The rotation, and the scale less its random part. A uniform random part uses one random number for all axes.
bool ParticleRenderer::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    const ParticleCpuSlot& slot = *particle.pCpuSlot;
    const nn::util::Float3 random = {slot.random0, slot.random1, slot.random2};
    particle.SetFloat3(m_RotateAttribute, *m_pParticleRotate);

    const nn::util::Float3& percent = *m_pParticleScaleRandomPercent;
    const bool isUniform = nn::util::math::fabs(percent.x - percent.y) < UniformDifference &&
                           nn::util::math::fabs(percent.x - percent.z) < UniformDifference;
    const nn::util::Float4& setScale = info.pEmitterSet->GetParticleScale();
    nn::util::Float3 scale;
    scale.x = m_pParticleScale->x * setScale.x * (1.0f - random.x * (percent.x / 100.0f));
    scale.y = m_pParticleScale->y * setScale.y * (1.0f - (isUniform ? random.x : random.y) * (percent.y / 100.0f));
    scale.z = m_pParticleScale->z * setScale.z * (1.0f - (isUniform ? random.x : random.z) * (percent.z / 100.0f));
    particle.SetFloat3(m_ScaleAttribute, scale);
    return true;
}

}  // namespace nn::vfx
