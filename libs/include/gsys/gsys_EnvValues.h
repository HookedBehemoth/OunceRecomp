// The scene's environment values: a value by its index, blended while the settings change.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_CloudScroll.h"
#include "gsys/gsys_EnvPaletteName.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_SafeString.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

template <typename T>
struct ParamResource;
struct RmScene;
struct WorldParam;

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

extern const agl::utl::ParameterTypeId EnvSettingsParamTypeId;

/// The override settings' parameters (the game's ResDemoPalette). isXX: whether the settings have a group of values.
struct EnvSettingsParam : agl::utl::InheritedParameterObj<EnvSettingsParam> {
    u8 reserved028[0x10] = {};
    nn::util::Float4 addSpecLightColor{};   // +0x038
    nn::util::Float3 addSpecLightDir{};   // +0x048
    f32 addSpecLightIntensity = 0.0f;   // +0x054
    f32 bakeLightCharaMulColorScale = 0.0f;   // +0x058
    f32 bakeLightCharaMulColorTemp = 0.0f;   // +0x05c
    f32 bakeLightCharaMulColorTint = 0.0f;   // +0x060
    f32 bloomClampedLuminanceOffset = 0.0f;   // +0x064
    f32 bloomIntensityScale = 0.0f;   // +0x068
    f32 bloomThresholdOffset = 0.0f;   // +0x06c
    f32 charaLightAzimuth = 0.0f;   // +0x070
    nn::util::Float4 charaLightColor{};   // +0x074
    f32 charaLightDampWidth = 0.0f;   // +0x084
    f32 charaLightElevation = 0.0f;   // +0x088
    f32 charaLightIntensity = 0.0f;   // +0x08c
    f32 charaLightSubAzimuth = 0.0f;   // +0x090
    nn::util::Float4 charaLightSubColor{};   // +0x094
    f32 charaLightSubElevation = 0.0f;   // +0x0a4
    f32 charaLightSubIntensity = 0.0f;   // +0x0a8
    nn::util::Float3 demoLeavesShadowViewAt{};   // +0x0ac
    nn::util::Float3 demoLeavesShadowViewPos{};   // +0x0b8
    f32 directSunAzimuth = 0.0f;   // +0x0c4
    f32 directSunElevation = 0.0f;   // +0x0c8
    f32 directSunElevationClamp = 0.0f;   // +0x0cc
    f32 exposureCompensation = 0.0f;   // +0x0d0
    f32 fogDensity = 0.0f;   // +0x0d4
    f32 fogFar = 0.0f;   // +0x0d8
    f32 fogNear = 0.0f;   // +0x0dc
    f32 ldShadowAOAffectRatioToSubChara = 0.0f;   // +0x0e0
    f32 ldShadowFadeEndDist = 0.0f;   // +0x0e4
    f32 ldShadowFadeStartDist = 0.0f;   // +0x0e8
    f32 ldShadowPolyOffsetOffset = 0.0f;   // +0x0ec
    f32 ldShadowPolyOffsetScale = 0.0f;   // +0x0f0
    f32 localDepthShadowAoModeRate = 0.0f;   // +0x0f4
    f32 localDepthShadowBlurWidth = 0.0f;   // +0x0f8
    f32 localDepthShadowDensity = 0.0f;   // +0x0fc
    nn::util::Float3 localDepthShadowDir{};   // +0x100
    u8 reserved10c[0x4] = {};
    f32 naviLightIntensity = 0.0f;   // +0x110
    f32 noseShadowDeformRatio = 0.0f;   // +0x114
    nn::util::Float4 paraFilterColor{};   // +0x118
    u8 reserved128[0x10] = {};
    f32 vfDensityScale1 = 0.0f;   // +0x138
    f32 vfDensityScale2 = 0.0f;   // +0x13c
    f32 vfDynamicLightScale = 0.0f;   // +0x140
    f32 vfFarDensity1 = 0.0f;   // +0x144
    f32 vfFarDensity2 = 0.0f;   // +0x148
    f32 vfFarFadeEnd1 = 0.0f;   // +0x14c
    f32 vfFarFadeEnd2 = 0.0f;   // +0x150
    f32 vfFarFadeStart1 = 0.0f;   // +0x154
    f32 vfFarFadeStart2 = 0.0f;   // +0x158
    f32 vfMainLightScale = 0.0f;   // +0x15c
    f32 vfNearDensity1 = 0.0f;   // +0x160
    f32 vfNearDensity2 = 0.0f;   // +0x164
    f32 vfNearFadeEnd1 = 0.0f;   // +0x168
    f32 vfNearFadeEnd2 = 0.0f;   // +0x16c
    f32 vfNearFadeStart1 = 0.0f;   // +0x170
    f32 vfNearFadeStart2 = 0.0f;   // +0x174
    f32 vfProbeBakeLightScale = 0.0f;   // +0x178
    f32 vfProbeBounceLightScale = 0.0f;   // +0x17c
    f32 vfProbeSkyLightScale = 0.0f;   // +0x180
    u8 reserved184[0x4] = {};
    f32 vignettingBlur = 0.0f;   // +0x188
    nn::util::Float4 vignettingColor{};   // +0x18c
    f32 vignettingGradationRange = 0.0f;   // +0x19c
    f32 vignettingRange = 0.0f;   // +0x1a0
    u8 reserved1a4[0x1c] = {};
    u8 isDemoLeavesShadowOverWrite = 0;   // +0x1c0
    u8 isDirectSunAzimuth = 0;   // +0x1c1
    u8 isDirectSunElevation = 0;   // +0x1c2
    u8 isDirectSunElevationClamp = 0;   // +0x1c3
    u8 reserved1c4[0x1] = {};
    u8 isEnableCharaLight = 0;   // +0x1c5
    u8 isEnableCharaLightMask = 0;   // +0x1c6
    u8 isEnableCharaLightSpecular = 0;   // +0x1c7
    u8 isEnableCharaLightSub = 0;   // +0x1c8
    u8 isEnableCharaLightSubSpecular = 0;   // +0x1c9
    u8 isEnableOverwriteVignetting = 0;   // +0x1ca
    u8 isEnableParaFilter = 0;   // +0x1cb
    u8 isEnableSsaoMacroMode = 0;   // +0x1cc
    u8 isEnableVignettingBlur = 0;   // +0x1cd
    u8 isEnableVignettingColor = 0;   // +0x1ce
    u8 isFog = 0;   // +0x1cf
    u8 isFogFar = 0;   // +0x1d0
    u8 isFogNear = 0;   // +0x1d1
    u8 isLocalDepthShadow = 0;   // +0x1d2
    u8 isLocalDepthShadowDir = 0;   // +0x1d3
    u8 isOverLDShadowFadeDist = 0;   // +0x1d4
    u8 isOverLDShadowPolygonOffset = 0;   // +0x1d5
    u8 isOverwriteAddSpecLight = 0;   // +0x1d6
    u8 isOverwriteAddSpecLightColor = 0;   // +0x1d7
    u8 isOverwriteAddSpecLightDir = 0;   // +0x1d8
    u8 isOverwriteAddSpecLightIntens = 0;   // +0x1d9
    u8 isOverwriteBakeLight = 0;   // +0x1da
    u8 isOverWriteBloom = 0;   // +0x1db
    u8 isOverwriteCharaLight = 0;   // +0x1dc
    u8 isOverwriteCharaLightSub = 0;   // +0x1dd
    u8 isOverwriteLocalDepthShadowAO = 0;   // +0x1de
    u8 isOverWriteNaviLight = 0;   // +0x1df
    u8 isOverwriteVolumeFog = 0;   // +0x1e0
    u8 reserved1e1[0x2] = {};
    u8 vfIsOverwriteDistanceDensity1 = 0;   // +0x1e3
    u8 vfIsOverwriteDistanceDensity2 = 0;   // +0x1e4
    u8 vfIsOverwriteLightScale = 0;   // +0x1e5
    u8 ownIsDirectSunAzimuth = 0;   // +0x1e6
    u8 ownDirectSunAzimuth = 0;   // +0x1e7
    u8 ownIsDirectSunElevation = 0;   // +0x1e8
    u8 ownDirectSunElevation = 0;   // +0x1e9
    u8 ownIsDirectSunElevationClamp = 0;   // +0x1ea
    u8 ownDirectSunElevationClamp = 0;   // +0x1eb
    u8 reserved1ec[0x2] = {};
    u8 ownIsFog = 0;   // +0x1ee
    u8 ownFogDensity = 0;   // +0x1ef
    u8 ownIsFogNear = 0;   // +0x1f0
    u8 ownFogNear = 0;   // +0x1f1
    u8 ownIsFogFar = 0;   // +0x1f2
    u8 ownFogFar = 0;   // +0x1f3
    u8 reserved1f4[0x2] = {};
    u8 ownIsOverwriteVolumeFog = 0;   // +0x1f6
    u8 ownVFIsOverwriteLightScale = 0;   // +0x1f7
    u8 ownVFMainLightScale = 0;   // +0x1f8
    u8 ownVFProbeBakeLightScale = 0;   // +0x1f9
    u8 ownVFProbeSkyLightScale = 0;   // +0x1fa
    u8 ownVFProbeBounceLightScale = 0;   // +0x1fb
    u8 ownVFDynamicLightScale = 0;   // +0x1fc
    u8 ownVFDensityScale1 = 0;   // +0x1fd
    u8 ownVFIsOverwriteDistanceDensity1 = 0;   // +0x1fe
    u8 ownVFNearDensity1 = 0;   // +0x1ff
    u8 ownVFNearFadeStart1 = 0;   // +0x200
    u8 ownVFNearFadeEnd1 = 0;   // +0x201
    u8 ownVFFarDensity1 = 0;   // +0x202
    u8 ownVFFarFadeStart1 = 0;   // +0x203
    u8 ownVFFarFadeEnd1 = 0;   // +0x204
    u8 ownVFDensityScale2 = 0;   // +0x205
    u8 ownVFIsOverwriteDistanceDensity2 = 0;   // +0x206
    u8 ownVFNearDensity2 = 0;   // +0x207
    u8 ownVFNearFadeStart2 = 0;   // +0x208
    u8 ownVFNearFadeEnd2 = 0;   // +0x209
    u8 ownVFFarDensity2 = 0;   // +0x20a
    u8 ownVFFarFadeStart2 = 0;   // +0x20b
    u8 ownVFFarFadeEnd2 = 0;   // +0x20c
    u8 ownExposureCompensation = 0;   // +0x20d
    u8 ownIsEnableCharaLight = 0;   // +0x20e
    u8 ownIsEnableCharaLightMask = 0;   // +0x20f
    u8 ownIsOverwriteCharaLight = 0;   // +0x210
    u8 ownCharaLightIntensity = 0;   // +0x211
    u8 ownCharaLightColor = 0;   // +0x212
    u8 ownCharaLightAzimuth = 0;   // +0x213
    u8 ownCharaLightElevation = 0;   // +0x214
    u8 ownCharaLightDampWidth = 0;   // +0x215
    u8 ownIsEnableCharaLightSpecular = 0;   // +0x216
    u8 ownIsEnableCharaLightSub = 0;   // +0x217
    u8 ownIsOverwriteCharaLightSub = 0;   // +0x218
    u8 ownCharaLightSubIntensity = 0;   // +0x219
    u8 ownCharaLightSubColor = 0;   // +0x21a
    u8 ownCharaLightSubAzimuth = 0;   // +0x21b
    u8 ownCharaLightSubElevation = 0;   // +0x21c
    u8 ownIsEnableCharaLightSubSpecular = 0;   // +0x21d
    u8 ownIsOverwriteAddSpecLight = 0;   // +0x21e
    u8 ownIsOverwriteAddSpecLightIntens = 0;   // +0x21f
    u8 ownAddSpecLightIntensity = 0;   // +0x220
    u8 ownIsOverwriteAddSpecLightDir = 0;   // +0x221
    u8 ownAddSpecLightDir = 0;   // +0x222
    u8 ownIsOverwriteAddSpecLightColor = 0;   // +0x223
    u8 ownAddSpecLightColor = 0;   // +0x224
    u8 ownIsOverwriteBakeLight = 0;   // +0x225
    u8 ownBakeLightCharaMulColorTemp = 0;   // +0x226
    u8 ownBakeLightCharaMulColorTint = 0;   // +0x227
    u8 ownBakeLightCharaMulColorScale = 0;   // +0x228
    u8 ownIsLocalDepthShadow = 0;   // +0x229
    u8 reserved22a[0x1] = {};
    u8 ownLocalDepthShadowBlurWidth = 0;   // +0x22b
    u8 ownLocalDepthShadowDensity = 0;   // +0x22c
    u8 ownIsLocalDepthShadowDir = 0;   // +0x22d
    u8 ownLocalDepthShadowDir = 0;   // +0x22e
    u8 ownIsOverwriteLocalDepthShadowAO = 0;   // +0x22f
    u8 ownLocalDepthShadowAoModeRate = 0;   // +0x230
    u8 ownIsOverLDShadowPolygonOffset = 0;   // +0x231
    u8 ownLDShadowPolyOffsetScale = 0;   // +0x232
    u8 ownLDShadowPolyOffsetOffset = 0;   // +0x233
    u8 ownIsOverLDShadowFadeDist = 0;   // +0x234
    u8 ownLDShadowFadeStartDist = 0;   // +0x235
    u8 ownLDShadowFadeEndDist = 0;   // +0x236
    u8 ownLDShadowAOAffectRatioToSubChara = 0;   // +0x237
    u8 ownNoseShadowDeformRatio = 0;   // +0x238
    u8 ownIsDemoLeavesShadowOverWrite = 0;   // +0x239
    u8 ownDemoLeavesShadowViewPos = 0;   // +0x23a
    u8 ownDemoLeavesShadowViewAt = 0;   // +0x23b
    u8 ownIsEnableOverwriteVignetting = 0;   // +0x23c
    u8 ownIsEnableVignettingBlur = 0;   // +0x23d
    u8 ownIsEnableVignettingColor = 0;   // +0x23e
    u8 reserved23f[0x1] = {};
    u8 ownVignettingRange = 0;   // +0x240
    u8 ownVignettingGradationRange = 0;   // +0x241
    u8 reserved242[0x2] = {};
    u8 ownVignettingBlur = 0;   // +0x244
    u8 ownVignettingColor = 0;   // +0x245
    u8 reserved246[0x2] = {};
    u8 ownIsOverWriteNaviLight = 0;   // +0x248
    u8 ownNaviLightIntensity = 0;   // +0x249
    u8 ownIsOverWriteBloom = 0;   // +0x24a
    u8 ownBloomThresholdOffset = 0;   // +0x24b
    u8 ownBloomIntensityScale = 0;   // +0x24c
    u8 ownBloomClampedLuminanceOffset = 0;   // +0x24d
    u8 ownIsEnableParaFilter = 0;   // +0x24e
    u8 reserved24f[0x2] = {};
    u8 ownParaFilterColor = 0;   // +0x251
    u8 ownIsEnableSsaoMacroMode = 0;   // +0x252
    u8 reserved253[0x5] = {};
};
static_assert(NN_OFFSETOF(EnvSettingsParam, addSpecLightColor) == 0x38);
static_assert(NN_OFFSETOF(EnvSettingsParam, localDepthShadowDir) == 0x100);
static_assert(NN_OFFSETOF(EnvSettingsParam, vignettingColor) == 0x18c);
static_assert(NN_OFFSETOF(EnvSettingsParam, isDemoLeavesShadowOverWrite) == 0x1c0);
static_assert(NN_OFFSETOF(EnvSettingsParam, vfIsOverwriteLightScale) == 0x1e5);
static_assert(NN_OFFSETOF(EnvSettingsParam, ownIsDirectSunAzimuth) == 0x1e6);
static_assert(NN_OFFSETOF(EnvSettingsParam, ownIsEnableSsaoMacroMode) == 0x252);
/// EnvSettingsParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&EnvSettingsParamTypeId,
                                 agl::utl::Inherit<&EnvSettingsParam::isDirectSunAzimuth,
                                                   &EnvSettingsParam::ownIsDirectSunAzimuth>,
                                 agl::utl::Inherit<&EnvSettingsParam::directSunAzimuth,
                                                   &EnvSettingsParam::ownDirectSunAzimuth>,
                                 agl::utl::Inherit<&EnvSettingsParam::isDirectSunElevation,
                                                   &EnvSettingsParam::ownIsDirectSunElevation>,
                                 agl::utl::Inherit<&EnvSettingsParam::directSunElevation,
                                                   &EnvSettingsParam::ownDirectSunElevation>,
                                 agl::utl::Inherit<&EnvSettingsParam::isDirectSunElevationClamp,
                                                   &EnvSettingsParam::ownIsDirectSunElevationClamp>,
                                 agl::utl::Inherit<&EnvSettingsParam::directSunElevationClamp,
                                                   &EnvSettingsParam::ownDirectSunElevationClamp>,
                                 agl::utl::Inherit<&EnvSettingsParam::isFog, &EnvSettingsParam::ownIsFog>,
                                 agl::utl::Inherit<&EnvSettingsParam::fogDensity, &EnvSettingsParam::ownFogDensity>,
                                 agl::utl::Inherit<&EnvSettingsParam::isFogNear, &EnvSettingsParam::ownIsFogNear>,
                                 agl::utl::Inherit<&EnvSettingsParam::fogNear, &EnvSettingsParam::ownFogNear>,
                                 agl::utl::Inherit<&EnvSettingsParam::isFogFar, &EnvSettingsParam::ownIsFogFar>,
                                 agl::utl::Inherit<&EnvSettingsParam::fogFar, &EnvSettingsParam::ownFogFar>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverwriteVolumeFog,
                                                   &EnvSettingsParam::ownIsOverwriteVolumeFog>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfIsOverwriteLightScale,
                                                   &EnvSettingsParam::ownVFIsOverwriteLightScale>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfMainLightScale,
                                                   &EnvSettingsParam::ownVFMainLightScale>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfProbeBakeLightScale,
                                                   &EnvSettingsParam::ownVFProbeBakeLightScale>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfProbeSkyLightScale,
                                                   &EnvSettingsParam::ownVFProbeSkyLightScale>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfProbeBounceLightScale,
                                                   &EnvSettingsParam::ownVFProbeBounceLightScale>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfDynamicLightScale,
                                                   &EnvSettingsParam::ownVFDynamicLightScale>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfDensityScale1,
                                                   &EnvSettingsParam::ownVFDensityScale1>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfIsOverwriteDistanceDensity1,
                                                   &EnvSettingsParam::ownVFIsOverwriteDistanceDensity1>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfNearDensity1,
                                                   &EnvSettingsParam::ownVFNearDensity1>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfNearFadeStart1,
                                                   &EnvSettingsParam::ownVFNearFadeStart1>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfNearFadeEnd1,
                                                   &EnvSettingsParam::ownVFNearFadeEnd1>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfFarDensity1,
                                                   &EnvSettingsParam::ownVFFarDensity1>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfFarFadeStart1,
                                                   &EnvSettingsParam::ownVFFarFadeStart1>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfFarFadeEnd1,
                                                   &EnvSettingsParam::ownVFFarFadeEnd1>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfDensityScale2,
                                                   &EnvSettingsParam::ownVFDensityScale2>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfIsOverwriteDistanceDensity2,
                                                   &EnvSettingsParam::ownVFIsOverwriteDistanceDensity2>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfNearDensity2,
                                                   &EnvSettingsParam::ownVFNearDensity2>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfNearFadeStart2,
                                                   &EnvSettingsParam::ownVFNearFadeStart2>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfNearFadeEnd2,
                                                   &EnvSettingsParam::ownVFNearFadeEnd2>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfFarDensity2,
                                                   &EnvSettingsParam::ownVFFarDensity2>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfFarFadeStart2,
                                                   &EnvSettingsParam::ownVFFarFadeStart2>,
                                 agl::utl::Inherit<&EnvSettingsParam::vfFarFadeEnd2,
                                                   &EnvSettingsParam::ownVFFarFadeEnd2>,
                                 agl::utl::Inherit<&EnvSettingsParam::exposureCompensation,
                                                   &EnvSettingsParam::ownExposureCompensation>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableCharaLight,
                                                   &EnvSettingsParam::ownIsEnableCharaLight>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableCharaLightMask,
                                                   &EnvSettingsParam::ownIsEnableCharaLightMask>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverwriteCharaLight,
                                                   &EnvSettingsParam::ownIsOverwriteCharaLight>,
                                 agl::utl::Inherit<&EnvSettingsParam::charaLightIntensity,
                                                   &EnvSettingsParam::ownCharaLightIntensity>,
                                 agl::utl::Inherit<&EnvSettingsParam::charaLightColor,
                                                   &EnvSettingsParam::ownCharaLightColor>,
                                 agl::utl::Inherit<&EnvSettingsParam::charaLightAzimuth,
                                                   &EnvSettingsParam::ownCharaLightAzimuth>,
                                 agl::utl::Inherit<&EnvSettingsParam::charaLightElevation,
                                                   &EnvSettingsParam::ownCharaLightElevation>,
                                 agl::utl::Inherit<&EnvSettingsParam::charaLightDampWidth,
                                                   &EnvSettingsParam::ownCharaLightDampWidth>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableCharaLightSpecular,
                                                   &EnvSettingsParam::ownIsEnableCharaLightSpecular>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableCharaLightSub,
                                                   &EnvSettingsParam::ownIsEnableCharaLightSub>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverwriteCharaLightSub,
                                                   &EnvSettingsParam::ownIsOverwriteCharaLightSub>,
                                 agl::utl::Inherit<&EnvSettingsParam::charaLightSubIntensity,
                                                   &EnvSettingsParam::ownCharaLightSubIntensity>,
                                 agl::utl::Inherit<&EnvSettingsParam::charaLightSubColor,
                                                   &EnvSettingsParam::ownCharaLightSubColor>,
                                 agl::utl::Inherit<&EnvSettingsParam::charaLightSubAzimuth,
                                                   &EnvSettingsParam::ownCharaLightSubAzimuth>,
                                 agl::utl::Inherit<&EnvSettingsParam::charaLightSubElevation,
                                                   &EnvSettingsParam::ownCharaLightSubElevation>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableCharaLightSubSpecular,
                                                   &EnvSettingsParam::ownIsEnableCharaLightSubSpecular>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverwriteAddSpecLight,
                                                   &EnvSettingsParam::ownIsOverwriteAddSpecLight>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverwriteAddSpecLightIntens,
                                                   &EnvSettingsParam::ownIsOverwriteAddSpecLightIntens>,
                                 agl::utl::Inherit<&EnvSettingsParam::addSpecLightIntensity,
                                                   &EnvSettingsParam::ownAddSpecLightIntensity>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverwriteAddSpecLightDir,
                                                   &EnvSettingsParam::ownIsOverwriteAddSpecLightDir>,
                                 agl::utl::Inherit<&EnvSettingsParam::addSpecLightDir,
                                                   &EnvSettingsParam::ownAddSpecLightDir>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverwriteAddSpecLightColor,
                                                   &EnvSettingsParam::ownIsOverwriteAddSpecLightColor>,
                                 agl::utl::Inherit<&EnvSettingsParam::addSpecLightColor,
                                                   &EnvSettingsParam::ownAddSpecLightColor>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverwriteBakeLight,
                                                   &EnvSettingsParam::ownIsOverwriteBakeLight>,
                                 agl::utl::Inherit<&EnvSettingsParam::bakeLightCharaMulColorTemp,
                                                   &EnvSettingsParam::ownBakeLightCharaMulColorTemp>,
                                 agl::utl::Inherit<&EnvSettingsParam::bakeLightCharaMulColorTint,
                                                   &EnvSettingsParam::ownBakeLightCharaMulColorTint>,
                                 agl::utl::Inherit<&EnvSettingsParam::bakeLightCharaMulColorScale,
                                                   &EnvSettingsParam::ownBakeLightCharaMulColorScale>,
                                 agl::utl::Inherit<&EnvSettingsParam::isLocalDepthShadow,
                                                   &EnvSettingsParam::ownIsLocalDepthShadow>,
                                 agl::utl::Inherit<&EnvSettingsParam::localDepthShadowBlurWidth,
                                                   &EnvSettingsParam::ownLocalDepthShadowBlurWidth>,
                                 agl::utl::Inherit<&EnvSettingsParam::localDepthShadowDensity,
                                                   &EnvSettingsParam::ownLocalDepthShadowDensity>,
                                 agl::utl::Inherit<&EnvSettingsParam::isLocalDepthShadowDir,
                                                   &EnvSettingsParam::ownIsLocalDepthShadowDir>,
                                 agl::utl::Inherit<&EnvSettingsParam::localDepthShadowDir,
                                                   &EnvSettingsParam::ownLocalDepthShadowDir>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverwriteLocalDepthShadowAO,
                                                   &EnvSettingsParam::ownIsOverwriteLocalDepthShadowAO>,
                                 agl::utl::Inherit<&EnvSettingsParam::localDepthShadowAoModeRate,
                                                   &EnvSettingsParam::ownLocalDepthShadowAoModeRate>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverLDShadowPolygonOffset,
                                                   &EnvSettingsParam::ownIsOverLDShadowPolygonOffset>,
                                 agl::utl::Inherit<&EnvSettingsParam::ldShadowPolyOffsetScale,
                                                   &EnvSettingsParam::ownLDShadowPolyOffsetScale>,
                                 agl::utl::Inherit<&EnvSettingsParam::ldShadowPolyOffsetOffset,
                                                   &EnvSettingsParam::ownLDShadowPolyOffsetOffset>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverLDShadowFadeDist,
                                                   &EnvSettingsParam::ownIsOverLDShadowFadeDist>,
                                 agl::utl::Inherit<&EnvSettingsParam::ldShadowFadeStartDist,
                                                   &EnvSettingsParam::ownLDShadowFadeStartDist>,
                                 agl::utl::Inherit<&EnvSettingsParam::ldShadowFadeEndDist,
                                                   &EnvSettingsParam::ownLDShadowFadeEndDist>,
                                 agl::utl::Inherit<&EnvSettingsParam::ldShadowAOAffectRatioToSubChara,
                                                   &EnvSettingsParam::ownLDShadowAOAffectRatioToSubChara>,
                                 agl::utl::Inherit<&EnvSettingsParam::noseShadowDeformRatio,
                                                   &EnvSettingsParam::ownNoseShadowDeformRatio>,
                                 agl::utl::Inherit<&EnvSettingsParam::isDemoLeavesShadowOverWrite,
                                                   &EnvSettingsParam::ownIsDemoLeavesShadowOverWrite>,
                                 agl::utl::Inherit<&EnvSettingsParam::demoLeavesShadowViewPos,
                                                   &EnvSettingsParam::ownDemoLeavesShadowViewPos>,
                                 agl::utl::Inherit<&EnvSettingsParam::demoLeavesShadowViewAt,
                                                   &EnvSettingsParam::ownDemoLeavesShadowViewAt>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableOverwriteVignetting,
                                                   &EnvSettingsParam::ownIsEnableOverwriteVignetting>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableVignettingBlur,
                                                   &EnvSettingsParam::ownIsEnableVignettingBlur>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableVignettingColor,
                                                   &EnvSettingsParam::ownIsEnableVignettingColor>,
                                 agl::utl::Inherit<&EnvSettingsParam::vignettingRange,
                                                   &EnvSettingsParam::ownVignettingRange>,
                                 agl::utl::Inherit<&EnvSettingsParam::vignettingGradationRange,
                                                   &EnvSettingsParam::ownVignettingGradationRange>,
                                 agl::utl::Inherit<&EnvSettingsParam::vignettingBlur,
                                                   &EnvSettingsParam::ownVignettingBlur>,
                                 agl::utl::Inherit<&EnvSettingsParam::vignettingColor,
                                                   &EnvSettingsParam::ownVignettingColor>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverWriteNaviLight,
                                                   &EnvSettingsParam::ownIsOverWriteNaviLight>,
                                 agl::utl::Inherit<&EnvSettingsParam::naviLightIntensity,
                                                   &EnvSettingsParam::ownNaviLightIntensity>,
                                 agl::utl::Inherit<&EnvSettingsParam::isOverWriteBloom,
                                                   &EnvSettingsParam::ownIsOverWriteBloom>,
                                 agl::utl::Inherit<&EnvSettingsParam::bloomThresholdOffset,
                                                   &EnvSettingsParam::ownBloomThresholdOffset>,
                                 agl::utl::Inherit<&EnvSettingsParam::bloomIntensityScale,
                                                   &EnvSettingsParam::ownBloomIntensityScale>,
                                 agl::utl::Inherit<&EnvSettingsParam::bloomClampedLuminanceOffset,
                                                   &EnvSettingsParam::ownBloomClampedLuminanceOffset>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableParaFilter,
                                                   &EnvSettingsParam::ownIsEnableParaFilter>,
                                 agl::utl::Inherit<&EnvSettingsParam::paraFilterColor,
                                                   &EnvSettingsParam::ownParaFilterColor>,
                                 agl::utl::Inherit<&EnvSettingsParam::isEnableSsaoMacroMode,
                                                   &EnvSettingsParam::ownIsEnableSsaoMacroMode>>
InheritedValues(const EnvSettingsParam*) { return {}; }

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
    const EnvSettingsParam* pParam = nullptr;   // +0x150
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
    template <f32 EnvSettingsParam::*OfParam>
    f32 GetValueOf(f32 EnvSettingsResult::*pOfResult) const;
    template <nn::util::Float4 EnvSettingsParam::*OfParam>
    nn::util::Float4 GetColorOf(nn::util::Float4 EnvSettingsResult::*pOfResult) const;
    template <nn::util::Float3 EnvSettingsParam::*OfParam>
    nn::util::Float3 GetVectorOf(nn::util::Float3 EnvSettingsResult::*pOfResult) const;
    /// Whether the result has the group's flag, else whether the parameters set the group
    template <u8 EnvSettingsParam::*Sets>
    bool HasGroup(u64 flag) const {
        if (pResult != nullptr) return (pResult->flags & flag) != 0;
        if (pResource == nullptr || pResource->pParam == nullptr) return false;
        return (pResource->pParam->Inherited<Sets>() & 1) != 0;
    }
    const EnvSettingsParam* GetParam() const { return pResource != nullptr ? pResource->pParam : nullptr; }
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

    static constexpr u32 Flag_Active = 1u << 1;
    static constexpr u32 Flag_SunIsUp = 1u << 2;
    static constexpr u32 Flag_MoonIsUp = 1u << 3;
    static constexpr u32 Flag_ShowsSun = 1u << 4;
    static constexpr u32 Flag_ShowsMoon = 1u << 5;
    static constexpr u32 Flag_LeavesProjectorReplaced = 1u << 6;
    static constexpr u32 Flag_SunInClouds = 1u << 7;         // the same two for what the clouds hide
    static constexpr u32 Flag_MoonInClouds = 1u << 8;
    static constexpr u32 Flag_WasSunInClouds = 1u << 9;      // the frame before
    static constexpr u32 Flag_WasMoonInClouds = 1u << 10;
    static constexpr u32 Flag_ShowsSkyObject = 1u << 11;
    static constexpr u32 Flag_LightOverridden = 1u << 12;    // the override settings gave the main light's direction

    u8 reserved000[8] = {};
    nn::os::MutexType mutex;      // +0x8
    u32 flags = 0;                // +0x28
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
