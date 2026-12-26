// The scene's environment values: a value by its index, blended while the settings change.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_CloudScroll.h"
#include "gsys/gsys_EnvPaletteName.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_SafeString.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_EnumFlags.h"
#include "settings/ResDemoPalette.h"

namespace game::wm {
struct WorldParam;
}  // namespace game::wm

namespace gsys {

template <typename T>
struct ParamResource;
struct RmScene;
using game::wm::WorldParam;

/// The indices of the scene's values (one numbering for the values, flags, colors and vectors). The names are the
/// game's: ResEnvPalette's fields, from 0x1a its fogs', from 0x5b the weather setting's.
namespace EnvPaletteValue {
constexpr s32 ExposureValue = 0x00;
constexpr s32 ExposureShadowCorrect = 0x01;
constexpr s32 ExposureBakeLightCorrect = 0x02;
constexpr s32 ExposureBakeLightMinLuminance = 0x03;
constexpr s32 ExposureBakeLightMaxLuminance = 0x04;
constexpr s32 BgDifColor = 0x05;   // a color
constexpr s32 BgDifIntensity = 0x06;
constexpr s32 CharaLightIntensity = 0x07;
constexpr s32 SubCharaLightIntensity = 0x08;
constexpr s32 FieldObjCharaLightIntensity = 0x09;
constexpr s32 AddSpecLightIntensity = 0x0a;
constexpr s32 SpecularIntensity = 0x0b;
constexpr s32 DirectionalLightBounceScale = 0x0c;
constexpr s32 SkyLightBounceScale = 0x0d;
constexpr s32 SkyLightAdhocScale = 0x0e;
constexpr s32 SkyCubeMapCoef = 0x0f;
constexpr s32 VolumeFogIsEnabled = 0x10;   // a flag
constexpr s32 VolumeFogDisableScatterFog = 0x11;
constexpr s32 VolumeFogMainLightScale = 0x12;
constexpr s32 VolumeFogProbeBakeLightScale = 0x13;
constexpr s32 VolumeFogProbeSkyLightScale = 0x14;
constexpr s32 VolumeFogProbeBounceLightScale = 0x15;
constexpr s32 VolumeFogDynamicLightScale = 0x16;
constexpr s32 VolumeFogModelVisibilityScale = 0x17;
constexpr s32 VolumeFogEnableFog1 = 0x18;   // a flag
constexpr s32 VolumeFogEnableFog2 = 0x19;
constexpr s32 FogEnableProjectionShadow = 0x1a;   // a flag; from here to 0x2d: of one of the two fogs (the kind)
constexpr s32 FogHeightFalloff = 0x1b;   // EHFFalloff
constexpr s32 FogHeightYOffset = 0x1c;   // EHFYOffset
constexpr s32 FogUseHeightMap = 0x1d;   // a flag
constexpr s32 FogCutoffAtHeightMapMin = 0x1e;   // a flag
constexpr s32 FogNoiseStrength = 0x1f;
constexpr s32 FogNearDensity = 0x20;
constexpr s32 FogNearFadeStart = 0x21;
constexpr s32 FogNearFadeEnd = 0x22;
constexpr s32 FogFarDensity = 0x23;
constexpr s32 FogFarFadeStart = 0x24;
constexpr s32 FogFarFadeEnd = 0x25;
constexpr s32 FogMieDensity = 0x26;
constexpr s32 FogMieAnisotropy = 0x27;
constexpr s32 FogMieColor = 0x28;   // a color
constexpr s32 FogRayleighDensity = 0x29;
constexpr s32 FogEmissionDensity = 0x2a;
constexpr s32 FogEmissionColor = 0x2b;   // a color
constexpr s32 FogAbsorptionDensity = 0x2c;
constexpr s32 FogAbsorptionColor = 0x2d;   // a color
constexpr s32 WhiteBalanceTemperature = 0x2e;
constexpr s32 WhiteBalanceTint = 0x2f;
constexpr s32 BloomClampedLuminance = 0x30;
constexpr s32 BloomThreshold = 0x31;
constexpr s32 BloomIntensity = 0x32;
constexpr s32 BloomComposePower = 0x33;
constexpr s32 BloomLayerUsesMainLightColor = 0x34;   // a flag of a layer (the kind)
constexpr s32 BloomLayerColor = 0x35;   // the same: its color
constexpr s32 BloomComposeColor = 0x36;   // a color
constexpr s32 CausticsIntensity = 0x37;
constexpr s32 CausticsReflectionIntensity = 0x38;
constexpr s32 CausticsShadowAffectedRatio = 0x39;
constexpr s32 SsrIntensityScale = 0x3a;
constexpr s32 SkySunColor = 0x3b;   // a color; w: SkySunColorIntensity
constexpr s32 SkyRayleighAmplifier = 0x3c;   // SkyRParam_rayleigh_amplifier, and so on
constexpr s32 SkyMieSymmetrical = 0x3d;
constexpr s32 SkyMieAmplifier = 0x3e;
constexpr s32 ScatterFogNear = 0x43;   // SfParam_near, and so on
constexpr s32 ScatterFogFar = 0x44;
constexpr s32 ScatterFogDensity = 0x45;
constexpr s32 ScatterFogAttenuation = 0x46;
constexpr s32 ScatterFogHorizontal = 0x47;
constexpr s32 CloudShadowRate = 0x48;
constexpr s32 DepthShadowStrength = 0x49;   // DepthShdowStrength
constexpr s32 LocalDepthShadowOverwrite = 0x4a;   // a flag
constexpr s32 LocalDepthShadowBlurWidth = 0x4b;
constexpr s32 FogColor = 0x4c;   // a color
constexpr s32 FogStart = 0x4d;
constexpr s32 FogEnd = 0x4e;
constexpr s32 FogAttenuationForGround = 0x4f;   // AfParam_attenuationForGrd
constexpr s32 FogAttenuationForSky = 0x50;   // AfParam_attenuationForSky
constexpr s32 AmbientIntensity = 0x51;
constexpr s32 CubeMapAmbientColor = 0x52;   // a color
constexpr s32 CubeMapFogDensityScale = 0x53;
constexpr s32 HasSunAngles = 0x55;   // a flag: the sun stands at the next two (degrees)
constexpr s32 SunElevation = 0x56;
constexpr s32 SunAzimuth = 0x57;
constexpr s32 LeavesShadowOverwrite = 0x58;   // a flag: the next two are the leaves' shadow projector's vectors
constexpr s32 LeavesShadowViewPos = 0x59;
constexpr s32 LeavesShadowViewAt = 0x5a;
constexpr s32 CloudAlphaMulRate = 0x5b;   // from here to 0x66: the weather setting's
constexpr s32 MaxWindPower = 0x5c;
constexpr s32 MinWindPower = 0x5d;
constexpr s32 RainExposureRate = 0x5e;
constexpr s32 SoftShadowRate = 0x5f;
constexpr s32 CloudyRatio = 0x60;   // 0: a blue sky, 1: a cloudy one
constexpr s32 RainEffect = 0x61;   // 1: the weather's effect is rain
constexpr s32 RainRatio = 0x65;   // rain or a thunderstorm
constexpr s32 SnowRatio = 0x66;
constexpr s32 SkyArbitraryColors = 0x6b;   // seven colors: SkyArbitraryColorHour0, 6, 12, ZenithA to D
constexpr s32 HemiLightColorTop = 0x72;   // a color
constexpr s32 HemiLightColorBottom = 0x73;   // a color
constexpr s32 HemiLightIntensity = 0x74;
constexpr s32 HemiLightIsEnableExposureLink = 0x75;   // a flag
constexpr s32 EffectCloudColors = 0x76;   // four colors
constexpr s32 FogDensityScale = 0x7b;   // VFDensityScale of a fog (the kind)
constexpr s32 HighlightsContrast = 0x7c;   // HighLightsContrast of the weather's influence
constexpr s32 HighlightsThreshold = 0x7d;
constexpr s32 HumidityWetRatio = 0x7e;
constexpr s32 LocalDepthShadowDgnAoRatio = 0x7f;
constexpr s32 LocalDepthShadowPlayerAoScale = 0x80;
constexpr s32 ScatterFogOppositionScale = 0x81;   // SfParam_oppositionscale
}  // namespace EnvPaletteValue

/// One set of environment settings (game logic). (Slots 0 to 5 are not used here.)
struct EnvValueSource {
    virtual ~EnvValueSource() = default;
    virtual void unkSlot10() = 0;
    virtual void unkSlot18() = 0;
    virtual void unkSlot20() = 0;
    virtual void unkSlot28() = 0;
    virtual bool GetFlag(s32 index, u32 kind) const = 0;                  // +0x30
    virtual f32 GetValue(s32 index, u32 kind) const = 0;                  // +0x38
    virtual nn::util::Float3 GetVector(s32 index, u32 kind) const = 0;    // +0x40
    virtual nn::util::Float4 GetColor(s32 index, u32 kind) const = 0;     // +0x48
};

/// How two settings' values are blended (f_803e7020 tells an index's)
enum class EnvBlendType : s32 {
    Linear = 0,
    Step = 2,
    Luminance = 3,   // colors only
    Log = 4,
    Power = 5,
};
EnvBlendType GetEnvBlendType(s32 index);
/// The value between two settings' (0: the previous, 1: the next)
f32 BlendEnvValues(EnvBlendType type, f32 previous, f32 next, f32 blend);

/// The settings in use: the blend goes from the previous ones to the next ones.
struct SceneEnvValues {
    void* pHeap = nullptr;
    u8 reserved008[8] = {};
    EnvValueSource* pBase = nullptr;       // +0x10: null: every value is 1
    EnvValueSource* pNext = nullptr;       // +0x18: null: the base
    EnvValueSource* pPrevious = nullptr;   // +0x20: null: the base
    nn::os::MutexType mutex;               // +0x28
    EnvPaletteName nextName;               // +0x48
    EnvPaletteName previousName;           // +0x168
    u8 jumps = 0;                          // +0x288: the frame's: the palette comes at once
    u8 pad289[3] = {};
    f32 blend = 0.0f;                      // +0x28c: 0: the previous, 1: the next

    /// Blends on to the frame's palette and updates the settings in use (wm_palette_select_update)
    void Update(const EnvPaletteRequest& request);

    f32 Get(s32 index, u32 kind);
    /// The game's own, for the sources that the game made (Get calls their virtual functions as libs')
    GUEST_CALL() f32 GetOfGame(s32 index, u32 kind);
    /// Gray when there are no settings
    nn::util::Float4 GetColor(s32 index, u32 kind);
    /// 0 when there are no settings
    nn::util::Float3 GetVector(s32 index, u32 kind);
    /// (a flag never blends: the next settings')
    bool GetFlag(s32 index, u32 kind);

private:
    f32 Blend(s32 index, u32 kind) const;
    void BlendByWeight(const EnvPaletteRequest& request);
    void BlendBySpeed(const EnvPaletteRequest& request);
    void Push(const EnvPaletteName& name);
    void Load(EnvValueSource** ppSource, const EnvPaletteName& name);
};
static_assert(NN_OFFSETOF(SceneEnvValues, previousName) == 0x168);
static_assert(NN_OFFSETOF(SceneEnvValues, mutex) == 0x28);
static_assert(NN_OFFSETOF(SceneEnvValues, blend) == 0x28c);

/// The settings of a name, in the heap (null: there is no such palette), and their end (not ported)
EnvValueSource* CreateEnvValueSource(const EnvPaletteName& name, void* pHeap);
void DestroyEnvValueSource(EnvValueSource* pSource);
/// The frame of the settings in use and of the scene's own (f_808a45b0, f_834378d0)
void UpdateEnvValueSources(SceneEnvValues& values, const EnvPaletteRequest& request);

/// How two of the override settings' values are blended
EnvBlendType GetDemoBlendType(DemoPaletteIndex index);

/// The override settings: settings on top of the scene's
struct EnvOverrideValues {
    using Index = DemoPaletteIndex;

    DemoPalette next;        // +0x000
    DemoPalette previous;    // +0x130
    f32 blend = 0.0f;        // +0x260

    /// Whether one of them has the flag
    bool GetFlag(Index index) const { return next.GetFlag(index) || previous.GetFlag(index); }
    /// 0 when neither has the value's flag
    f32 GetValue(Index index) const;
    GUEST_CALL() f32 GetValueOfGame(Index index) const;
    /// White when neither has the color's flag
    nn::util::Float4 GetColor(Index index) const;
    /// 0 when neither has the vector's flag
    nn::util::Float3 GetVector(Index index) const;
    /// (who asks for these two looks at their flag)
    nn::util::Float2 GetVector2(Index index) const;
    s32 GetInt(Index index) const;
    /// Blends between two settings, loading the ones that are not there yet
    void Set(const sead::SafeString& previousName, const sead::SafeString& nextName, f32 weight, bool usesFile);

private:
    f32 BlendValue(Index index, bool hasNext, bool hasPrevious) const;
    nn::util::Float4 BlendColor(Index index, Index flag) const;
    nn::util::Float3 BlendVector(Index index, bool hasNext, bool hasPrevious) const;
};
static_assert(NN_OFFSETOF(EnvOverrideValues, previous) == 0x130);
static_assert(NN_OFFSETOF(EnvOverrideValues, blend) == 0x260);

/// EnvWorldParams::flags
enum class EnvWorldParamsFlag : u32 {
    None = 0,
    Active = 1u << 1,
    SunIsUp = 1u << 2,
    MoonIsUp = 1u << 3,
    ShowsSun = 1u << 4,
    ShowsMoon = 1u << 5,
    LeavesProjectorReplaced = 1u << 6,
    SunInClouds = 1u << 7,   // the same two for what the clouds hide
    MoonInClouds = 1u << 8,
    WasSunInClouds = 1u << 9,   // the frame before
    WasMoonInClouds = 1u << 10,
    ShowsSkyObject = 1u << 11,
    LightOverridden = 1u << 12,   // the override settings gave the main light's direction
};
NN_UTIL_ENUM_FLAGS(EnvWorldParamsFlag)

/// The scene's world parameters.
struct EnvWorldParams {
    /// The adjusted values' indices
    enum Adjusted : s32 {
        Adjusted_MaxWindPower = 1,
        Adjusted_MinWindPower = 2,
        Adjusted_Exposure = 0xd,
        Adjusted_RainRatio = 0x11,
        Adjusted_SnowRatio = 0x12,
        Adjusted_CloudyRatio = 0x13,
    };

    u8 reserved000[8] = {};
    nn::os::MutexType mutex;      // +0x8
    EnvWorldParamsFlag flags = EnvWorldParamsFlag::None;  // +0x28
    u8 pad02c[4] = {};
    const ParamResource<WorldParam>* pParamResource = nullptr;   // +0x30
    nn::util::Float3 sunAxis{};   // +0x38: the sun turns about it
    nn::util::Float3 moonAxis{};  // +0x44
    nn::util::Float3 noonBase{};  // +0x50: what is turned: where the sun rises
    u8 pad05c[4] = {};
    SceneEnvValues values;        // +0x60
    CloudScroll clouds;           // +0x2f0
    EnvOverrideValues overrideValues;  // +0x448
    f32 adjustedExposure = 0.0f;  // +0x6b0: in EV
    f32 exposure = 0.0f;          // +0x6b4: in EV

    /// 0 for any other index
    GUEST_REPLACE() f32 GetAdjusted(s32 index);

private:
    f32 GetExposure();
};
static_assert(NN_OFFSETOF(EnvWorldParams, noonBase) == 0x50);
static_assert(NN_OFFSETOF(EnvWorldParams, values) == 0x60);
static_assert(NN_OFFSETOF(EnvWorldParams, clouds) == 0x2f0);
static_assert(NN_OFFSETOF(EnvWorldParams, overrideValues) == 0x448);
static_assert(NN_OFFSETOF(EnvWorldParams, exposure) == 0x6b4);

}  // namespace gsys
