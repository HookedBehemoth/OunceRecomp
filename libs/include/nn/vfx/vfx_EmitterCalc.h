#pragma once

#include "nn/vfx/vfx_Emission.h"

namespace nn::vfx {

/// An emitter's frame, and what it adds to its set's totals
struct EmitterCalcInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    CurveFunctionSource* pCurveFunctions = nullptr;
    u64 userData = 0;
    const ComputeGroup* pComputeGroup = nullptr;
    s32* pComputeCount = nullptr;
    s32 core = 0;
    u32 reserved34 = 0;
    s64 calcTime = 0;                      // out: nanoseconds
    s32 cpuParticleCount = 0;              // added to
    u32 reserved44 = 0;
    u64 reserved48 = 0;
    u8 isCatchUp = 0;                      // +0x50: the CPU moves a GPU emitter's particles
    u8 reserved51[7] = {};
};
static_assert(NN_OFFSETOF(EmitterCalcInfo, core) == 0x30);
static_assert(NN_OFFSETOF(EmitterCalcInfo, isCatchUp) == 0x50);

struct ModuleCalcBeginInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Random* pRandom = nullptr;
    u64 userData = 0;
    s32 core = -1;
    u32 reserved2c = 0;
};

struct RendererCalcInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 userData = 0;
    s32 core = -1;
    u32 reserved24 = 0;
};

struct ModulePostCalcInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    Random* pRandom = nullptr;
    u64 userData = 0;
    s32 core = 0;
    u32 reserved34 = 0;
};

struct RendererPostCalcInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 userData = 0;
    s32 core = 0;
    u32 reserved2c = 0;
};

struct ModuleFinishInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    ParticleAttributeBuffer* pAttributes = nullptr;
    u64 reserved20 = 0;
    u64 userData = 0;
    s32 core = 0;
    u32 reserved34 = 0;
};

struct ModuleRestartInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    Random* pRandom = nullptr;
    u64 userData = 0;
    s32 core = 0;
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

/// An emitter set's frame
struct EmitterSetCalcInfo {
    CurveFunctionSource* pCurveFunctions = nullptr;
    System* pSystem = nullptr;
    ComputeGroup* pComputeGroup = nullptr;   // where the emitters the GPU computes are listed
    s32* pComputeCount = nullptr;
    u64 userData = 0;
    u64 emitterUserData = 0;                 // out, from the set's setup: the user data of its emitters' events
    s64 calcTime = 0;                        // out: nanoseconds
    u64 reserved38[3] = {};
    u8 isFirstCalc = 0;                      // +0x50: the first frame since the GPU's last copy
    u8 reserved51[7] = {};
};
static_assert(NN_OFFSETOF(EmitterSetCalcInfo, isFirstCalc) == 0x50);

struct StateCallbackInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    u64 userData = 0;
    s32 core = -1;                          // not set for an emitter set's
    u32 reserved1c = 0;
};

/// Writing an emitter's GPU data
struct EmitterGpuWriteInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    u64 userData = 0;
    s32 copy = 0;
    u32 reserved1c = 0;
};

// The same, for its modules and renderers
struct GpuWriteInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    Emitter* pEmitter = nullptr;
    u64 userData = 0;
    s32 copy = 0;
    u32 reserved24 = 0;
};

struct SetGpuWriteInfo {
    System* pSystem = nullptr;
    u64 userData = 0;
};

struct EmitterStateInfo {
    System* pSystem = nullptr;
    EmitterSet* pEmitterSet = nullptr;
    u64 reserved10 = 0;
    u64 userData = 0;
    s32 core = -1;
    u32 reserved24 = 0;
};

}  // namespace nn::vfx
