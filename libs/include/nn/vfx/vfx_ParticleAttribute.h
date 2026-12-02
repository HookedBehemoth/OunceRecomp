#pragma once

#include "nn/types.h"

namespace nn::vfx {

// Where a particle attribute is kept (ParticleAttributeRef::source); any other source: the attribute buffer
enum ParticleAttributeSource : s32 {
    ParticleAttributeSource_LifeSlot = 1,      // ParticleLifeSlot::birthTime
    ParticleAttributeSource_Lifespan = 2,      // ParticleLifeSlot::lifespan
    ParticleAttributeSource_CpuSlot00 = 3,     // ParticleCpuSlot::unk00
    ParticleAttributeSource_CpuSlot0c = 4,     // ParticleCpuSlot::unk0c
    ParticleAttributeSource_CpuSlot28 = 5,     // ParticleCpuSlot::unk28
    ParticleAttributeSource_CpuSlot18 = 6,     // ParticleCpuSlot::unk18
    ParticleAttributeSource_CpuSlot1c = 7,     // ParticleCpuSlot::unk1c
    ParticleAttributeSource_CpuSlot20 = 8,     // ParticleCpuSlot::unk20
    ParticleAttributeSource_CpuSlot24 = 9,     // ParticleCpuSlot::unk24
};

struct ParticleAttributeBuffer;

// A particle attribute's location (Emitter +0x758 / +0x770, returned by value by f_805e9f50 / f_8003d220)
struct ParticleAttributeRef {
    ParticleAttributeBuffer* pBuffer = nullptr;
    u64 offset = 0;                            // in the attribute buffer's record
    u8 unk10 = 0;
    u8 reserved11[3] = {};
    ParticleAttributeSource source{};
};
static_assert(NN_OFFSETOF(ParticleAttributeRef, offset) == 0x08);
static_assert(NN_OFFSETOF(ParticleAttributeRef, source) == 0x14);
static_assert(sizeof(ParticleAttributeRef) == 0x18);

}  // namespace nn::vfx
