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

struct WorldEnv : EnvWorldParams {
    enum class LightMode : u32 {
        Override = 0,   // the override settings decide
        Off = 1,
        On = 2,
    };
    static constexpr u32 Flag_NoFog = 1u << 0;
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
    u8 reserved850[0x280] = {};
    nn::util::Float4 lightningColor{};         // +0xad0
    u8 reservedAe0[0x14] = {};
    f32 lightning = 0.0f;                      // +0xaf4: the main light's flash
    f32 skyFogOverride = 0.0f;                 // +0xaf8: to fixed sky fog values
    u8 reservedAfc[0x184] = {};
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

private:
    bool HasOverrides() const;
    void ApplyMainLight(EnvLightState& light, WorldManager& manager);
    void ApplyCharaLights(const EnvPlayer& player);
    void ApplyCharaLightFlags(RmScene& scene, const RmRoot& root);
    void ApplyLightColor(RmScene& scene);
    void ApplyAmbient(RmScene& scene);
    void ApplyHemisphere(RmScene& scene);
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
