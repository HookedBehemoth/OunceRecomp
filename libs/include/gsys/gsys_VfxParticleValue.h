#pragma once

#include "nn/types.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {

/// A particle's value by where it is kept (gsys' renderers read a particle's position and random number this way)
inline const u8* GetParticleValue(const nn::vfx::ParticleAccessor& particle, const nn::vfx::ParticleAttributeRef& attr) {
    const auto* pCpu = reinterpret_cast<const u8*>(particle.pCpuSlot);
    switch (attr.source) {
        case nn::vfx::ParticleAttributeSource_LifeSlot: return reinterpret_cast<const u8*>(particle.pLifeSlot);
        case nn::vfx::ParticleAttributeSource_CpuSlot00: return pCpu;
        case nn::vfx::ParticleAttributeSource_CpuSlot0c: return pCpu + 0x0c;
        case nn::vfx::ParticleAttributeSource_CpuSlot28: return pCpu + 0x28;
        case nn::vfx::ParticleAttributeSource_CpuSlot18: return pCpu + 0x18;
        case nn::vfx::ParticleAttributeSource_CpuSlot1c: return pCpu + 0x1c;
        case nn::vfx::ParticleAttributeSource_CpuSlot20: return pCpu + 0x20;
        case nn::vfx::ParticleAttributeSource_CpuSlot24: return pCpu + 0x24;
        default:
            return particle.pAttributes->pData + static_cast<s64>(particle.index) * particle.pAttributes->stride +
                   attr.offset;
    }
}

}  // namespace gsys
