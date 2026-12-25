#pragma once

#include "nn/types.h"

namespace nn::vfx {

// Where a particle attribute is kept (ParticleAttributeRef::source); any other source: the attribute buffer
enum ParticleAttributeSource : s32 {
    ParticleAttributeSource_LifeSlot = 1,      // ParticleLifeSlot::birthTime
    ParticleAttributeSource_Lifespan = 2,      // ParticleLifeSlot::lifespan
    ParticleAttributeSource_Position = 3,      // ParticleCpuSlot::position
    ParticleAttributeSource_Velocity = 4,      // ParticleCpuSlot::velocity
    ParticleAttributeSource_LastDelta = 5,     // ParticleCpuSlot::lastDelta
    ParticleAttributeSource_CpuSlot18 = 6,     // ParticleCpuSlot::random0
    ParticleAttributeSource_CpuSlot1c = 7,     // ParticleCpuSlot::random1
    ParticleAttributeSource_CpuSlot20 = 8,     // ParticleCpuSlot::random2
    ParticleAttributeSource_CpuSlot24 = 9,     // ParticleCpuSlot::random3
};

struct ParticleAttributeBuffer;

// A particle attribute's location (Emitter +0x758 / +0x770, returned by value by f_805e9f50 / f_8003d220)
struct ParticleAttributeRef {
    ParticleAttributeBuffer* pBuffer = nullptr;
    u64 offset = 0;                            // in the attribute buffer's record
    u8 unk10 = 0;                              // +0x10: the channel description's bits 27 and up (no reader known)
    u8 reserved11[3] = {};
    ParticleAttributeSource source{};
};
static_assert(NN_OFFSETOF(ParticleAttributeRef, offset) == 0x08);
static_assert(NN_OFFSETOF(ParticleAttributeRef, source) == 0x14);
static_assert(sizeof(ParticleAttributeRef) == 0x18);

}  // namespace nn::vfx
