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

/// The environment's own (the float above pi / 180)
constexpr f32 DegreesToRadians = 0.017453294f;

/// The indices of the override settings' values, flags, colors and vectors. The names are those of the game's
/// ResDemoPalette, by its field visitor.
namespace EnvSettingsValue {
constexpr s32 IsDirectSunAzimuth = 0x00;
constexpr s32 DirectSunAzimuth = 0x01;
constexpr s32 IsDirectSunElevation = 0x02;
constexpr s32 DirectSunElevation = 0x03;
constexpr s32 IsDirectSunElevationClamp = 0x04;
constexpr s32 DirectSunElevationClamp = 0x05;
constexpr s32 IsFog = 0x06;
constexpr s32 FogDensity = 0x07;
constexpr s32 IsFogNear = 0x08;
constexpr s32 FogNear = 0x09;
constexpr s32 IsFogFar = 0x0a;
constexpr s32 FogFar = 0x0b;
constexpr s32 IsOverwriteVolumeFog = 0x0c;
constexpr s32 VFIsOverwriteLightScale = 0x0d;
constexpr s32 VFMainLightScale = 0x0e;
constexpr s32 VFProbeBakeLightScale = 0x0f;
constexpr s32 VFProbeSkyLightScale = 0x10;
constexpr s32 VFProbeBounceLightScale = 0x11;
constexpr s32 VFDynamicLightScale = 0x12;
constexpr s32 VFDensityScale1 = 0x13;
constexpr s32 VFIsOverwriteDistanceDensity1 = 0x14;
constexpr s32 VFNearDensity1 = 0x15;
constexpr s32 VFNearFadeStart1 = 0x16;
constexpr s32 VFNearFadeEnd1 = 0x17;
constexpr s32 VFFarDensity1 = 0x18;
constexpr s32 VFFarFadeStart1 = 0x19;
constexpr s32 VFFarFadeEnd1 = 0x1a;
constexpr s32 VFDensityScale2 = 0x1b;
constexpr s32 VFIsOverwriteDistanceDensity2 = 0x1c;
constexpr s32 VFNearDensity2 = 0x1d;
constexpr s32 VFNearFadeStart2 = 0x1e;
constexpr s32 VFNearFadeEnd2 = 0x1f;
constexpr s32 VFFarDensity2 = 0x20;
constexpr s32 VFFarFadeStart2 = 0x21;
constexpr s32 VFFarFadeEnd2 = 0x22;
constexpr s32 ExposureCompensation = 0x23;
constexpr s32 IsEnableCharaLight = 0x24;
constexpr s32 IsEnableCharaLightMask = 0x25;
constexpr s32 IsOverwriteCharaLight = 0x26;
constexpr s32 CharaLightIntensity = 0x27;
constexpr s32 CharaLightColor = 0x28;
constexpr s32 CharaLightAzimuth = 0x29;
constexpr s32 CharaLightElevation = 0x2a;
constexpr s32 CharaLightDampWidth = 0x2b;
constexpr s32 IsEnableCharaLightSpecular = 0x2c;
constexpr s32 IsEnableCharaLightSub = 0x2d;
constexpr s32 IsOverwriteCharaLightSub = 0x2e;
constexpr s32 CharaLightSubIntensity = 0x2f;
constexpr s32 CharaLightSubColor = 0x30;
constexpr s32 CharaLightSubAzimuth = 0x31;
constexpr s32 CharaLightSubElevation = 0x32;
constexpr s32 IsEnableCharaLightSubSpecular = 0x33;
constexpr s32 IsOverwriteAddSpecLight = 0x34;
constexpr s32 IsOverwriteAddSpecLightIntens = 0x35;
constexpr s32 AddSpecLightIntensity = 0x36;
constexpr s32 IsOverwriteAddSpecLightDir = 0x37;
constexpr s32 AddSpecLightDir = 0x38;
constexpr s32 IsOverwriteAddSpecLightColor = 0x39;
constexpr s32 AddSpecLightColor = 0x3a;
constexpr s32 IsOverwriteBakeLight = 0x3b;
constexpr s32 BakeLightCharaMulColorTemp = 0x3c;
constexpr s32 BakeLightCharaMulColorTint = 0x3d;
constexpr s32 BakeLightCharaMulColorScale = 0x3e;
constexpr s32 IsLocalDepthShadow = 0x3f;
constexpr s32 LocalDepthShadowQuality = 0x40;
constexpr s32 LocalDepthShadowBlurWidth = 0x41;
constexpr s32 LocalDepthShadowDensity = 0x42;
constexpr s32 IsLocalDepthShadowDir = 0x43;
constexpr s32 LocalDepthShadowDir = 0x44;
constexpr s32 IsOverwriteLocalDepthShadowAO = 0x45;
constexpr s32 LocalDepthShadowAoModeRate = 0x46;
constexpr s32 IsOverLDShadowPolygonOffset = 0x47;
constexpr s32 LDShadowPolyOffsetScale = 0x48;
constexpr s32 LDShadowPolyOffsetOffset = 0x49;
constexpr s32 IsOverLDShadowFadeDist = 0x4a;
constexpr s32 LDShadowFadeStartDist = 0x4b;
constexpr s32 LDShadowFadeEndDist = 0x4c;
constexpr s32 LDShadowAOAffectRatioToSubChara = 0x4d;
constexpr s32 NoseShadowDeformRatio = 0x4e;
constexpr s32 IsDemoLeavesShadowOverWrite = 0x4f;
constexpr s32 DemoLeavesShadowViewPos = 0x50;
constexpr s32 DemoLeavesShadowViewAt = 0x51;
constexpr s32 IsEnableOverwriteVignetting = 0x52;
constexpr s32 IsEnableVignettingBlur = 0x53;
constexpr s32 IsEnableVignettingColor = 0x54;
constexpr s32 VignettingShapeType = 0x55;
constexpr s32 VignettingRange = 0x56;
constexpr s32 VignettingGradationRange = 0x57;
constexpr s32 VignettingShapeScale = 0x58;
constexpr s32 VignettingShapeOffset = 0x59;
constexpr s32 VignettingBlur = 0x5a;
constexpr s32 VignettingColor = 0x5b;
constexpr s32 VignettingBlendType = 0x5c;
constexpr s32 IsOverWriteNaviLight = 0x5d;
constexpr s32 NaviLightIntensity = 0x5e;
constexpr s32 IsOverWriteBloom = 0x5f;
constexpr s32 BloomThresholdOffset = 0x60;
constexpr s32 BloomIntensityScale = 0x61;
constexpr s32 BloomClampedLuminanceOffset = 0x62;
constexpr s32 IsEnableParaFilter = 0x63;
constexpr s32 ParaFilterFadeStartPos = 0x64;
constexpr s32 ParaFilterFadeEndPos = 0x65;
constexpr s32 ParaFilterColor = 0x66;
constexpr s32 IsEnableSsaoMacroMode = 0x67;
}  // namespace EnvSettingsValue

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

using game::wm::ResDemoPalette;

/// The override settings already worked out, with the groups of values they set
struct EnvSettingsResult {
    static constexpr u64 IsDirectSunAzimuth = 1ull << 0;
    static constexpr u64 IsDirectSunElevation = 1ull << 1;
    static constexpr u64 IsDirectSunElevationClamp = 1ull << 2;
    static constexpr u64 IsFog = 1ull << 3;
    static constexpr u64 IsFogNear = 1ull << 4;
    static constexpr u64 IsFogFar = 1ull << 5;
    static constexpr u64 IsOverwriteVolumeFog = 1ull << 6;
    static constexpr u64 VFIsOverwriteLightScale = 1ull << 7;
    static constexpr u64 VFIsOverwriteDistanceDensity1 = 1ull << 8;
    static constexpr u64 VFIsOverwriteDistanceDensity2 = 1ull << 9;
    static constexpr u64 IsEnableCharaLight = 1ull << 10;
    static constexpr u64 IsEnableCharaLightMask = 1ull << 11;
    static constexpr u64 IsEnableCharaLightSpecular = 1ull << 12;
    static constexpr u64 IsEnableCharaLightSub = 1ull << 13;
    static constexpr u64 IsOverwriteCharaLight = 1ull << 14;
    static constexpr u64 IsOverwriteCharaLightSub = 1ull << 15;
    static constexpr u64 IsEnableCharaLightSubSpecular = 1ull << 16;
    static constexpr u64 IsOverwriteAddSpecLight = 1ull << 17;
    static constexpr u64 IsOverwriteAddSpecLightIntens = 1ull << 18;
    static constexpr u64 IsOverwriteAddSpecLightDir = 1ull << 19;
    static constexpr u64 IsOverwriteAddSpecLightColor = 1ull << 20;
    static constexpr u64 IsOverwriteBakeLight = 1ull << 21;
    static constexpr u64 IsLocalDepthShadow = 1ull << 22;
    static constexpr u64 IsLocalDepthShadowDir = 1ull << 23;
    static constexpr u64 IsOverwriteLocalDepthShadowAO = 1ull << 24;
    static constexpr u64 IsOverLDShadowPolygonOffset = 1ull << 25;
    static constexpr u64 IsOverLDShadowFadeDist = 1ull << 26;
    static constexpr u64 IsDemoLeavesShadowOverWrite = 1ull << 27;
    static constexpr u64 IsEnableOverwriteVignetting = 1ull << 28;
    static constexpr u64 IsEnableVignettingBlur = 1ull << 29;
    static constexpr u64 IsEnableVignettingColor = 1ull << 30;
    static constexpr u64 IsOverWriteNaviLight = 1ull << 31;
    static constexpr u64 IsOverWriteBloom = 1ull << 32;
    static constexpr u64 IsEnableParaFilter = 1ull << 33;
    static constexpr u64 IsEnableSsaoMacroMode = 1ull << 34;

    nn::util::Float4 charaLightColor{};   // +0x00
    nn::util::Float4 charaLightSubColor{};   // +0x10
    nn::util::Float4 vignettingColor{};   // +0x20
    nn::util::Float4 addSpecLightColor{};   // +0x30
    nn::util::Float4 paraFilterColor{};   // +0x40
    u8 reserved050[0x20] = {};
    nn::util::Float3 localDepthShadowDir{};   // +0x70
    nn::util::Float3 demoLeavesShadowViewPos{};   // +0x7c
    nn::util::Float3 demoLeavesShadowViewAt{};   // +0x88
    nn::util::Float3 addSpecLightDir{};   // +0x94
    u8 reserved0a0[0xc] = {};
    f32 directSunAzimuth = 0.0f;   // +0x0ac
    f32 directSunElevation = 0.0f;   // +0x0b0
    f32 directSunElevationClamp = 0.0f;   // +0x0b4
    f32 fogDensity = 0.0f;   // +0x0b8
    f32 fogNear = 0.0f;   // +0x0bc
    f32 fogFar = 0.0f;   // +0x0c0
    f32 vfMainLightScale = 0.0f;   // +0x0c4
    f32 vfProbeBakeLightScale = 0.0f;   // +0x0c8
    f32 vfProbeSkyLightScale = 0.0f;   // +0x0cc
    f32 vfProbeBounceLightScale = 0.0f;   // +0x0d0
    f32 vfDynamicLightScale = 0.0f;   // +0x0d4
    f32 vfDensityScale1 = 0.0f;   // +0x0d8
    f32 vfNearDensity1 = 0.0f;   // +0x0dc
    f32 vfNearFadeStart1 = 0.0f;   // +0x0e0
    f32 vfNearFadeEnd1 = 0.0f;   // +0x0e4
    f32 vfFarDensity1 = 0.0f;   // +0x0e8
    f32 vfFarFadeStart1 = 0.0f;   // +0x0ec
    f32 vfFarFadeEnd1 = 0.0f;   // +0x0f0
    f32 vfDensityScale2 = 0.0f;   // +0x0f4
    f32 vfNearDensity2 = 0.0f;   // +0x0f8
    f32 vfNearFadeStart2 = 0.0f;   // +0x0fc
    f32 vfNearFadeEnd2 = 0.0f;   // +0x100
    f32 vfFarDensity2 = 0.0f;   // +0x104
    f32 vfFarFadeStart2 = 0.0f;   // +0x108
    f32 vfFarFadeEnd2 = 0.0f;   // +0x10c
    f32 exposureCompensation = 0.0f;   // +0x110
    f32 charaLightIntensity = 0.0f;   // +0x114
    f32 charaLightAzimuth = 0.0f;   // +0x118
    f32 charaLightElevation = 0.0f;   // +0x11c
    f32 charaLightDampWidth = 0.0f;   // +0x120
    f32 charaLightSubIntensity = 0.0f;   // +0x124
    f32 charaLightSubAzimuth = 0.0f;   // +0x128
    f32 charaLightSubElevation = 0.0f;   // +0x12c
    f32 addSpecLightIntensity = 0.0f;   // +0x130
    f32 bakeLightCharaMulColorTemp = 0.0f;   // +0x134
    f32 bakeLightCharaMulColorTint = 0.0f;   // +0x138
    f32 bakeLightCharaMulColorScale = 0.0f;   // +0x13c
    f32 localDepthShadowBlurWidth = 0.0f;   // +0x140
    f32 localDepthShadowDensity = 0.0f;   // +0x144
    f32 localDepthShadowAoModeRate = 0.0f;   // +0x148
    f32 ldShadowPolyOffsetScale = 0.0f;   // +0x14c
    f32 ldShadowPolyOffsetOffset = 0.0f;   // +0x150
    f32 ldShadowFadeStartDist = 0.0f;   // +0x154
    f32 ldShadowFadeEndDist = 0.0f;  // +0x158
    f32 ldShadowAOAffectRatioToSubChara = 0.0f;  // +0x15c
    f32 noseShadowDeformRatio = 0.0f;  // +0x160
    f32 vignettingRange = 0.0f;      // +0x164
    f32 vignettingGradationRange = 0.0f;  // +0x168
    f32 vignettingBlur = 0.0f;       // +0x16c
    f32 naviLightIntensity = 0.0f;   // +0x170
    f32 bloomThresholdOffset = 0.0f;  // +0x174
    f32 bloomIntensityScale = 0.0f;  // +0x178
    f32 bloomClampedLuminanceOffset = 0.0f;  // +0x17c
    u64 flags = 0;                   // +0x180: Is* and the two VFIsOverwriteDistanceDensity
};
static_assert(NN_OFFSETOF(EnvSettingsResult, localDepthShadowDir) == 0x70);
static_assert(NN_OFFSETOF(EnvSettingsResult, flags) == 0x180);

struct EnvSettingsResource {
    u8 reserved000[0x150] = {};
    const ResDemoPalette* pParam = nullptr;   // +0x150
};
static_assert(NN_OFFSETOF(EnvSettingsResource, pParam) == 0x150);

/// One of the override settings
struct EnvSettings {
    const EnvSettingsResult* pResult = nullptr;       // +0x000: null: the resource's
    const EnvSettingsResource* pResource = nullptr;   // +0x008
    sead::FixedSafeString<0x100> name;                // +0x010: of the settings, empty: none
    nn::util::Float4 defaultColor{};                  // +0x120: without a result and a resource

    /// Whether the settings have the group of values with this flag index (no for an index that is not a flag)
    bool HasFlag(s32 index) const;
    nn::util::Float4 GetColor(s32 index) const;       // black for an index that is not a color
    nn::util::Float3 GetVector(s32 index) const;      // 0 for an index that is not a vector
    bool HasValue(s32 index) const;
    f32 GetValue(s32 index) const;                    // 0 for an index that is not a value
    bool IsSet() const { return pResult != nullptr || GetParam() != nullptr; }
    /// The settings with this name: a result of the manager's, or with usesFile the file's (f_811f6b40, not ported)
    void Load(const sead::SafeString& settingsName, bool usesFile);
    void Clear();

private:
    /// A value of the result when there is one, else the parameters' (0 without them)
    template <const f32& (ResDemoPalette::*OfParam)() const>
    f32 GetValueOf(f32 EnvSettingsResult::*pOfResult) const;
    template <const nn::util::Float4& (ResDemoPalette::*OfParam)() const>
    nn::util::Float4 GetColorOf(nn::util::Float4 EnvSettingsResult::*pOfResult) const;
    template <const nn::util::Float3& (ResDemoPalette::*OfParam)() const>
    nn::util::Float3 GetVectorOf(nn::util::Float3 EnvSettingsResult::*pOfResult) const;
    /// Whether the result has the group's flag, else whether the parameters set the group
    template <const bool& (ResDemoPalette::*Sets)() const>
    bool HasGroup(u64 flag) const {
        if (pResult != nullptr) return (pResult->flags & flag) != 0;
        if (pResource == nullptr || pResource->pParam == nullptr) return false;
        return (pResource->pParam->*Sets)();
    }
    const ResDemoPalette* GetParam() const { return pResource != nullptr ? pResource->pParam : nullptr; }
};
static_assert(sizeof(EnvSettings) == 0x130);

/// How two of these settings' values are blended
EnvBlendType GetEnvSettingsBlendType(s32 index);

/// The override settings: settings on top of the scene's
struct EnvOverrideValues {
    EnvSettings next;        // +0x000
    EnvSettings previous;    // +0x130
    f32 blend = 0.0f;        // +0x260

    /// 0 when neither sets the value (f_803e57d0; the kind is not read)
    f32 Get(s32 index, u32 kind) const;
    /// White when neither sets the color
    nn::util::Float4 GetColor(s32 index) const;
    /// 0 when neither sets the vector
    nn::util::Float3 GetVector(s32 index) const;
    /// Whether one of them has the flag
    bool HasFlag(s32 index) const { return next.HasFlag(index) || previous.HasFlag(index); }
    /// Blends between two settings, loading the ones that are not there yet
    void Set(const sead::SafeString& previousName, const sead::SafeString& nextName, f32 weight, bool usesFile);
};
static_assert(NN_OFFSETOF(EnvSettings, defaultColor) == 0x120);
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
    f32 GetAdjusted(s32 index, RmScene& scene);

private:
    f32 GetExposure(RmScene& scene);
};
static_assert(NN_OFFSETOF(EnvWorldParams, noonBase) == 0x50);
static_assert(NN_OFFSETOF(EnvWorldParams, values) == 0x60);
static_assert(NN_OFFSETOF(EnvWorldParams, clouds) == 0x2f0);
static_assert(NN_OFFSETOF(EnvWorldParams, overrideValues) == 0x448);
static_assert(NN_OFFSETOF(EnvWorldParams, exposure) == 0x6b4);

}  // namespace gsys
