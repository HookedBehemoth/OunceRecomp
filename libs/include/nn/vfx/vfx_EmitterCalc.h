#pragma once

#include "nn/vfx/vfx_Emission.h"

namespace nn::vfx {

/// An emitter's frame, and what it adds to its set's totals
struct EmitterCalcInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    EmitterSet* pEmitterSet10 = nullptr;   // the same set (the emitters don't read it)
    u64 unk18 = 0;
    u64 unk20 = 0;
    u64 unk28 = 0;
    s32 unk30 = 0;
    u32 reserved34 = 0;
    s64 calcTime = 0;                      // out: nanoseconds
    s32 cpuParticleCount = 0;              // added to
    u32 reserved44 = 0;
    u64 reserved48 = 0;
    u8 isGpuDataWritten = 0;               // +0x50 (?): a GPU emitter's particles are moved by the CPU this time
    u8 reserved51[7] = {};
};
static_assert(NN_OFFSETOF(EmitterCalcInfo, unk30) == 0x30);
static_assert(NN_OFFSETOF(EmitterCalcInfo, isGpuDataWritten) == 0x50);

struct ModuleCalcBeginInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Random* pRandom = nullptr;
    u64 unk20 = 0;
    s32 unk28 = -1;
    u32 reserved2c = 0;
};

struct RendererCalcInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 unk18 = 0;
    s32 unk20 = -1;
    u32 reserved24 = 0;
};

struct ModulePostCalcInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    Random* pRandom = nullptr;
    u64 unk28 = 0;
    s32 unk30 = 0;
    u32 reserved34 = 0;
};

struct RendererPostCalcInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 unk20 = 0;
    s32 unk28 = 0;
    u32 reserved2c = 0;
};

struct ModuleFinishInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 reserved20 = 0;
    u64 unk28 = 0;
    s32 unk30 = 0;
    u32 reserved34 = 0;
};

struct ModuleRestartInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Random* pRandom = nullptr;
    u64 unk20 = 0;
    s32 unk28 = 0;
    u32 reserved2c = 0;
    u64 reserved30[3] = {};
};

struct ParticlePreCalcInfo {
    Emitter* pEmitter = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    System* pSystem = nullptr;
    Random* pRandom = nullptr;
    u64 userData = 0;
};
static_assert(sizeof(ParticlePreCalcInfo) == 0x28);

struct ParticleCalcInfo {
    nn::util::Float3 position{};           // before this frame
    nn::util::Float3 velocity{};
    Emitter* pEmitter = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    System* pSystem = nullptr;
    Random* pRandom = nullptr;
    u64 userData = 0;
};
static_assert(sizeof(ParticleCalcInfo) == 0x40);

struct EmitterStateInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    u64 reserved10 = 0;
    u64 unk18 = 0;
    s32 unk20 = -1;
    u32 reserved24 = 0;
};

}  // namespace nn::vfx
