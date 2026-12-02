// The world's environment: what the weather and the time give the scene, written into it every frame.
#pragma once

#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvPalette.h"
#include "gsys/gsys_EnvValues.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Random.h"

namespace gsys {

struct SceneShadingAnalyzer;

/// The scene's object at +0xca8, with the values the world sets
struct WorldCa8 : EnvCa8 {
    u8 reserved1e9[0x1f] = {};
    f32 unk208 = 0.0f;                  // +0x208: 1: not active
    u8 reserved20c[0x3c] = {};
    f32 unk248 = 0.0f;                  // +0x248
};
static_assert(NN_OFFSETOF(WorldCa8, unk208) == 0x208);
static_assert(NN_OFFSETOF(WorldCa8, unk248) == 0x248);

extern const agl::utl::ParameterTypeId VolumeFogNoiseParamTypeId;
extern const agl::utl::ParameterTypeId WorldParamTypeId;

/// The parameter object game__world__VolumeFogNoiseParam
struct VolumeFogNoiseParam : agl::utl::ParameterObjHeader {
    u8 reserved028[0x10] = {};
    f32 noise1Cutoff = 0.0f;                 // +0x38
    nn::util::Float3 noise1Scale{};          // +0x3c
    f32 noise1Strength = 0.0f;               // +0x48
    nn::util::Float3 noise1Velocity{};       // +0x4c
    f32 noise2Cutoff = 0.0f;                 // +0x58
    nn::util::Float3 noise2Scale{};          // +0x5c
    f32 noise2Strength = 0.0f;               // +0x68
    nn::util::Float3 noise2Velocity{};       // +0x6c
    f32 windScale = 0.0f;                    // +0x78
    u8 ownWindScale = 0;                     // +0x7c
    u8 ownNoise1Scale = 0;                   // +0x7d
    u8 ownNoise1Velocity = 0;                // +0x7e
    u8 ownNoise1Strength = 0;                // +0x7f
    u8 ownNoise1Cutoff = 0;                  // +0x80
    u8 ownNoise2Scale = 0;                   // +0x81
    u8 ownNoise2Velocity = 0;                // +0x82
    u8 ownNoise2Strength = 0;                // +0x83
    u8 ownNoise2Cutoff = 0;                  // +0x84
};
static_assert(NN_OFFSETOF(VolumeFogNoiseParam, noise2Velocity) == 0x6c);
static_assert(NN_OFFSETOF(VolumeFogNoiseParam, ownWindScale) == 0x7c);

/// The parameter object of a world (game__world__WorldParam)
struct WorldParam : agl::utl::ParameterObjHeader {
    u8 reserved028[0x70] = {};
    const VolumeFogNoiseParam* pVolumeFogNoise = nullptr;   // +0x98
    u8 reserved0a0[0x30] = {};
    f32 unkD0 = 0.0f;                              // +0xd0
    u8 reserved0d4[0x28] = {};
    f32 unkFc = 0.0f;                              // +0xfc
    f32 unk100 = 0.0f;                             // +0x100
    u8 reserved104[0x34] = {};
    f32 volumeFogConstantZPow = 0.0f;              // +0x138
    f32 volumeFogEndDistance = 0.0f;               // +0x13c
    nn::util::Float3 volumeFogResScale1{};         // +0x140: rendering mode 1's
    nn::util::Float3 volumeFogResScale{};          // +0x14c
    f32 volumeFogStartDistance = 0.0f;             // +0x158
    u8 reserved15c[0x14] = {};
    u8 volumeFogEnableConstantZPow = 0;            // +0x170
    u8 volumeFogEnableNoise = 0;                   // +0x171
    u8 reserved172[0x26] = {};
    u8 ownVolumeFogStartDistance = 0;              // +0x198
    u8 ownVolumeFogEndDistance = 0;                // +0x199
    u8 ownVolumeFogEnableNoise = 0;                // +0x19a
    u8 ownVolumeFogNoise = 0;                      // +0x19b
    u8 reserved19c[3] = {};
    u8 ownUnkD0 = 0;                               // +0x19f
    u8 ownUnkFc = 0;                               // +0x1a0
    u8 ownUnk100 = 0;                              // +0x1a1
    u8 ownVolumeFogResScale1 = 0;                  // +0x1a2
    u8 ownVolumeFogResScale = 0;                   // +0x1a3
    u8 ownVolumeFogEnableConstantZPow = 0;         // +0x1a4
    u8 ownVolumeFogConstantZPow = 0;               // +0x1a5
};
static_assert(NN_OFFSETOF(WorldParam, pVolumeFogNoise) == 0x98);
static_assert(NN_OFFSETOF(WorldParam, unkFc) == 0xfc);
static_assert(NN_OFFSETOF(WorldParam, volumeFogConstantZPow) == 0x138);
static_assert(NN_OFFSETOF(WorldParam, volumeFogStartDistance) == 0x158);
static_assert(NN_OFFSETOF(WorldParam, volumeFogEnableConstantZPow) == 0x170);
static_assert(NN_OFFSETOF(WorldParam, ownVolumeFogStartDistance) == 0x198);
static_assert(NN_OFFSETOF(WorldParam, ownVolumeFogConstantZPow) == 0x1a5);

/// The weather manager's part that is used here
struct WorldManager {
    u8 reserved000[0x4e8] = {};
    sead::Random random;                // +0x4e8
};
static_assert(NN_OFFSETOF(WorldManager, random) == 0x4e8);

/// The engine globals the world's environment is written to
struct WorldEnvGlobals {
    EnvPlayer* pPlayer = nullptr;
    const RmRoot* pRoot = nullptr;
    WorldManager* pManager = nullptr;
    f32* pRainRate = nullptr;
};

/// Values the game sets for a frame, in place of the world's (NaN: none)
struct WorldEnvOverride {
    u8 reserved0000[0x10d8] = {};
    f32 sky698 = 0.0f;                  // +0x10d8
    f32 sky6b8 = 0.0f;                  // +0x10dc
};
static_assert(NN_OFFSETOF(WorldEnvOverride, sky6b8) == 0x10dc);

struct WorldEnv : EnvWorldParams {
    enum class LightMode : u32 {
        Override = 0,   // the override settings decide
        Off = 1,
        On = 2,
    };
    static constexpr u32 Flag_NoFog = 1u << 0;
    static constexpr u32 Flag_NoVolumeFog = 1u << 4;
    static constexpr u32 Flag_OwnDiffuseAmbient = 1u << 6;

    u8 reserved6b8[4] = {};
    f32 exposureScale = 0.0f;                  // +0x6bc
    f32 baseExposureScale = 0.0f;              // +0x6c0
    u8 reserved6c4[0x18] = {};
    nn::util::Float3 mainLightDirection{};     // +0x6dc
    u8 reserved6e8[0xc] = {};
    nn::util::Float4 mainLightColor{};         // +0x6f4
    f32 mainLightIntensity = 0.0f;             // +0x704
    u8 reserved708[0x10] = {};
    CharaLightUpdater charaLights[3];          // +0x718
    u8 reserved850[0x54] = {};
    f32 sunHeightAngle = 0.0f;                 // +0x8a4
    u8 reserved8a8[0x228] = {};
    nn::util::Float4 lightningColor{};         // +0xad0
    u8 reservedAe0[0x14] = {};
    f32 lightning = 0.0f;                      // +0xaf4: the main light's flash
    f32 skyFogOverride = 0.0f;                 // +0xaf8: to fixed sky fog values
    u8 reservedAfc[0x30] = {};
    nn::util::Float3 sunDirection{};           // +0xb2c: to the sun
    u8 reservedB38[0x24] = {};
    f32 skyB5c = 0.0f;                         // +0xb5c
    u8 reservedB60[0x120] = {};
    f32 skyFogLimit = 0.0f;                    // +0xc80: to the limits below
    u8 reservedC84[4] = {};
    f32 skyFogMaxDensity = 0.0f;               // +0xc88
    u8 reservedC8c[4] = {};
    f32 skyFogMinStart = 0.0f;                 // +0xc90
    f32 skyFogMinEnd = 0.0f;                   // +0xc94
    u8 reservedC98[4] = {};
    f32 appliedDiffuseAmbient = 0.0f;          // +0xc9c: NaN: none yet
    f32 appliedSpecularAmbient = 0.0f;         // +0xca0
    u8 reservedCa4[0x54] = {};
    u32 flagsCf8 = 0;                          // +0xcf8
    u8 reservedCfc[4] = {};
    LightMode characterLightMode{};            // +0xd00
    u8 reservedD04[0x30] = {};
    f32 ownDiffuseAmbient = 0.0f;              // +0xd34

    void ApplyExposure(const WorldEnvGlobals& globals);
    void ApplyLights(const WorldEnvGlobals& globals);
    void ApplySkyFog(const WorldEnvGlobals& globals);
    void ApplyVolumeFog(const WorldEnvGlobals& globals);
    void ApplySky(const WorldEnvGlobals& globals, const WorldEnvOverride& override);

private:
    template <typename V>
    const V& GetParam(V WorldParam::*pValue, u8 WorldParam::*pOwn) const {
        return agl::utl::GetInheritedValue(pParamResource->pParam, pValue, pOwn, WorldParamTypeId);
    }
    bool HasOverrides() const;
    void ApplyMainLight(EnvLightState& light, WorldManager& manager);
    void ApplyCharaLights(const EnvPlayer& player);
    void ApplyCharaLightFlags(RmScene& scene, const RmRoot& root);
    void ApplyLightColor(RmScene& scene);
    void ApplyAmbient(RmScene& scene);
    void ApplyHemisphere(RmScene& scene);
    void ApplySkyColors(RmSkyGround& sky);
    void ApplySkyDistanceFog(RmSkyGround& sky, const EnvSkyFog* pFog);
    void SetVolumeFogNoise(VolumeFogRecord& record) const;
    void SetVolumeFogSets(VolumeFogRecord& record);
    void ApplyBlendedLight(RmScene& scene, EnvLight& light);
};
static_assert(NN_OFFSETOF(WorldEnv, exposureScale) == 0x6bc);
static_assert(NN_OFFSETOF(WorldEnv, mainLightDirection) == 0x6dc);
static_assert(NN_OFFSETOF(WorldEnv, mainLightIntensity) == 0x704);
static_assert(NN_OFFSETOF(WorldEnv, charaLights) == 0x718);
static_assert(NN_OFFSETOF(WorldEnv, lightningColor) == 0xad0);
static_assert(NN_OFFSETOF(WorldEnv, skyFogLimit) == 0xc80);
static_assert(NN_OFFSETOF(WorldEnv, appliedDiffuseAmbient) == 0xc9c);
static_assert(NN_OFFSETOF(WorldEnv, flagsCf8) == 0xcf8);
static_assert(NN_OFFSETOF(WorldEnv, ownDiffuseAmbient) == 0xd34);

/// Puts the exposure into the scene and its parameters (exposure_env_set, not ported)
void SetSceneExposure(RmScene& scene, f32 ev, f32 scale, f32 baseScale, bool isForced);
/// Set the material parameters p_dynamic_diffuse_ambient_intensity and its specular one (not ported)
void SetDiffuseAmbientIntensity(RmScene& scene, f32 intensity);
void SetSpecularAmbientIntensity(RmScene& scene, f32 intensity);
/// The scene's unkEd4 from a color temperature (nothing is done when these are the last ones)
void SetSceneLightTemperature(RmScene& scene, f32 kelvin, f32 tint, f32 scale);

}  // namespace gsys
