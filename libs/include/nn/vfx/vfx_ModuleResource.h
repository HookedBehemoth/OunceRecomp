#pragma once

#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterInit.h"

namespace nn::vfx {

// What the module resources have found of their modules' values already (null: the module looks for it)

// f_8128ad20 (its values: vfx_emission_time_res_init)
struct EmissionTimeBasedResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
    bool HasMaxParticleCount() const override { return true; }                 // f_8128b360
    s32 CalcMaxParticleCount(const MaxParticleArgs& args) const override;       // f_8128b2c0

    const s32* pDuration = nullptr;                    // +0x20
    const s32* pInterval = nullptr;
    const s32* pStartFrame = nullptr;
    const s32* pRandomInterval = nullptr;
    const u8* pIsOneTime = nullptr;
    const f32* pRate = nullptr;
    const f32* pRateRandom = nullptr;                  // +0x50
    u8 reserved58[0x20] = {};
    u64 rateId = 0;                                    // +0x78: "<owner>/<its name>/EmissionRate"
    u8 reserved80[0x20] = {};
    FloatChannelRef rateRange{};                       // +0xa0: the rate's smallest and largest
    IntChannelRef intervalRange{};                     // +0xb0: the interval's
    const u8* pIsInfiniteLifespan = nullptr;           // +0xc0: the owner's
};
static_assert(NN_OFFSETOF(EmissionTimeBasedResource, rateId) == 0x78);
static_assert(NN_OFFSETOF(EmissionTimeBasedResource, rateRange) == 0xa0);
static_assert(NN_OFFSETOF(EmissionTimeBasedResource, intervalRange) == 0xb0);
static_assert(NN_OFFSETOF(EmissionTimeBasedResource, pIsInfiniteLifespan) == 0xc0);

// f_81289f80 (its values: f_8128a020)
struct EmissionDistanceBasedResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
    bool HasMaxParticleCount() const override { return true; }                 // f_8128a280
    // f_8128a260: as many as it says
    s32 CalcMaxParticleCount(const MaxParticleArgs&) const override {
        return pMaxParticleCount == nullptr ? 0 : *pMaxParticleCount;
    }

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
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;

    u8 reserved20[8] = {};
    const u8* pIsInfinite = nullptr;                   // +0x28
    const f32* pRandom = nullptr;
    u8 reserved38[0x20] = {};
    u64 lifespanId = 0;                                // +0x58
};
static_assert(NN_OFFSETOF(LifetimeResource, lifespanId) == 0x58);

struct StartingVelocityResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;

    u8 reserved20[8] = {};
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
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;

    u8 reserved20[0x10] = {};
    const f32* pRate = nullptr;                        // +0x30
    const f32* pMaxSpeed = nullptr;
};
static_assert(NN_OFFSETOF(InheritVelocityResource, pMaxSpeed) == 0x38);

/// FadeOut (0x4a4ffd72046d5cbc, f_81288bf0 / f_81288c60)
struct FadeOutResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;
    AlignedSize GetModuleSize() override { return {0x40, 8}; }   // f_81288be0

    const s32* pAlphaFadeOutType = nullptr;            // +0x20
    const s32* pScaleFadeOutType = nullptr;
    const s32* pFadeOutTime = nullptr;
    const u8* pIsStoppingEmission = nullptr;           // +0x38
};
static_assert(NN_OFFSETOF(FadeOutResource, pIsStoppingEmission) == 0x38);

// Where the random numbers' seed comes from
enum RandomType : s32 {
    RandomType_System = 0,   // each time another
    RandomType_Set = 1,      // the set's
    RandomType_Fixed = 2,    // from the effect file
};

struct RandomnessResource : public ModuleResource {
    bool OnInit(const char* pData, ModuleResourceInitInfo& info) override;

    const s32* pRandomType = nullptr;                  // +0x20
    const s32* pSeed = nullptr;
};
static_assert(NN_OFFSETOF(RandomnessResource, pSeed) == 0x28);

}  // namespace nn::vfx
