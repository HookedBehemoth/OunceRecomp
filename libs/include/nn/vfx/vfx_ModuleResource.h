#pragma once

#include "nn/vfx/vfx_EmitterInit.h"

namespace nn::vfx {

// What the module resources have found of their modules' values already (null: the module looks for it)

struct EmissionTimeBasedResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;

    u8 reserved08[0x18] = {};
    const s32* pDuration = nullptr;                    // +0x20
    const s32* pInterval = nullptr;
    const s32* pStartFrame = nullptr;
    const s32* pRandomInterval = nullptr;
    const u8* pIsOneTime = nullptr;
    const f32* pRate = nullptr;
    const f32* pRateRandom = nullptr;                  // +0x50
    u8 reserved58[0x20] = {};
    u64 rateId = 0;                                    // +0x78
};
static_assert(NN_OFFSETOF(EmissionTimeBasedResource, rateId) == 0x78);

struct EmissionDistanceBasedResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;

    u8 reserved08[0x18] = {};
    const s32* pMaxParticleCount = nullptr;            // +0x20
    const s32* pDuration = nullptr;
    const s32* pStartFrame = nullptr;
    const u8* pIsOneTime = nullptr;
    const f32* pInterval = nullptr;
    const f32* pMaxDelta = nullptr;
    const f32* pMinDelta = nullptr;
    const f32* pCutOff = nullptr;                      // +0x58
};
static_assert(NN_OFFSETOF(EmissionDistanceBasedResource, pCutOff) == 0x58);

struct LifetimeResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;

    u8 reserved08[0x20] = {};
    const u8* pIsInfinite = nullptr;                   // +0x28
    const f32* pRandom = nullptr;
    u8 reserved38[0x20] = {};
    u64 lifespanId = 0;                                // +0x58
};
static_assert(NN_OFFSETOF(LifetimeResource, lifespanId) == 0x58);

struct StartingVelocityResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;

    u8 reserved08[0x20] = {};
    const u8* pIsWorldDirection = nullptr;             // +0x28
    const f32* pOutwardSpeed = nullptr;
    const f32* pHorizontalSpeed = nullptr;
    const f32* pDirectionalSpeed = nullptr;
    const f32* pConeAngle = nullptr;
    const f32* pRandom = nullptr;                      // +0x50
    u8 reserved58[8] = {};
    const nn::util::Float3* pDirection = nullptr;
    const nn::util::Float3* pSpread = nullptr;         // +0x68
};
static_assert(NN_OFFSETOF(StartingVelocityResource, pSpread) == 0x68);

struct InheritVelocityResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;

    u8 reserved08[0x28] = {};
    const f32* pRate = nullptr;                        // +0x30
    const f32* pMaxSpeed = nullptr;
};
static_assert(NN_OFFSETOF(InheritVelocityResource, pMaxSpeed) == 0x38);

// Where the random numbers' seed comes from
enum RandomType : s32 {
    RandomType_System = 0,   // each time another
    RandomType_Set = 1,      // the set's
    RandomType_Fixed = 2,    // from the effect file
};

struct RandomnessResource : public ModuleResource {
    bool Init(const char* pName, ModuleResourceInitInfo& info) override;

    u8 reserved08[0x18] = {};
    const s32* pRandomType = nullptr;                  // +0x20
    const s32* pSeed = nullptr;
};
static_assert(NN_OFFSETOF(RandomnessResource, pSeed) == 0x28);

}  // namespace nn::vfx
