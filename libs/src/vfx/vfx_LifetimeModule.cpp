// How long a new particle lives. Its own file: the lifespan channel it calls is the engine's.
#include "nn/vfx/vfx_Emission.h"

namespace nn::vfx {

bool LifetimeModule::OnParticleInit(ParticleAccessor& particle, ParticleInitInfo& info) {
    s32 lifespan = 0xfffffff;
    if (m_IsInfinite != 1 || (info.pEmitter->GetOwner()->isEndless & 1) == 0) {
        const f32 factor = (100.0f - info.pRandom->GetF32() * *m_pRandomPercent) * 0.01f;
        IntChannel::Args args;
        args.pModule = this;
        args.particleIndex = particle.index;
        const s32 value = m_Lifespan.pChannel->Evaluate(args);
        const s32 randomized = static_cast<s32>(factor * static_cast<f32>(value));
        lifespan = static_cast<s32>(info.pEmitterSet->GetLifeScale() * static_cast<f32>(randomized));
    }
    particle.SetInt(info.pEmitter->GetLifespanAttribute(), lifespan);
    (*info.ppLifeSlots)[particle.index].lifespan = lifespan;
    return true;
}

}  // namespace nn::vfx
