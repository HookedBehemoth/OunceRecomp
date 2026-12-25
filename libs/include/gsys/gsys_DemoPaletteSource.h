// Where a demo's settings on top of the scene's come from: baked ones, or an object of the game's ResDemoPalette.
#pragma once

#include "agl/agl_Parameter.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_SafeString.h"

namespace game::wm {
struct ResDemoPalette;
}  // namespace game::wm

namespace gsys {

/// The settings of a ResDemoPalette with nothing left to look up in a parent: the colors, the vectors, the numbers, a
/// bit a flag. The game finds them by the hash of their name.
struct BakedDemoPalette {
    nn::util::Float4 charaLightColor{};   // +0x00
    nn::util::Float4 charaLightSubColor{};   // +0x10
    nn::util::Float4 vignettingColor{};   // +0x20
    nn::util::Float4 addSpecLightColor{};   // +0x30
    nn::util::Float4 paraFilterColor{};   // +0x40
    nn::util::Float2 vignettingShapeScale{};   // +0x50
    nn::util::Float2 vignettingShapeOffset{};   // +0x58
    nn::util::Float2 paraFilterFadeStartPos{};   // +0x60
    nn::util::Float2 paraFilterFadeEndPos{};   // +0x68
    nn::util::Float3 localDepthShadowDir{};   // +0x70
    nn::util::Float3 demoLeavesShadowViewPos{};   // +0x7c
    nn::util::Float3 demoLeavesShadowViewAt{};   // +0x88
    nn::util::Float3 addSpecLightDir{};   // +0x94
    s32 localDepthShadowQuality = 0;   // +0x0a0
    s32 vignettingShapeType = 0;   // +0x0a4
    s32 vignettingBlendType = 0;   // +0x0a8
    agl::utl::Degree directSunAzimuth{};   // +0x0ac
    agl::utl::Degree directSunElevation{};   // +0x0b0
    agl::utl::Degree directSunElevationClamp{};   // +0x0b4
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
    agl::utl::Degree charaLightAzimuth{};   // +0x118
    agl::utl::Degree charaLightElevation{};   // +0x11c
    f32 charaLightDampWidth = 0.0f;   // +0x120
    f32 charaLightSubIntensity = 0.0f;   // +0x124
    agl::utl::Degree charaLightSubAzimuth{};   // +0x128
    agl::utl::Degree charaLightSubElevation{};   // +0x12c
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
    f32 ldShadowFadeEndDist = 0.0f;   // +0x158
    f32 ldShadowAOAffectRatioToSubChara = 0.0f;   // +0x15c
    f32 noseShadowDeformRatio = 0.0f;   // +0x160
    f32 vignettingRange = 0.0f;   // +0x164
    f32 vignettingGradationRange = 0.0f;   // +0x168
    f32 vignettingBlur = 0.0f;   // +0x16c
    f32 naviLightIntensity = 0.0f;   // +0x170
    f32 bloomThresholdOffset = 0.0f;   // +0x174
    f32 bloomIntensityScale = 0.0f;   // +0x178
    f32 bloomClampedLuminanceOffset = 0.0f;   // +0x17c
    // +0x180
    u64 isDirectSunAzimuth : 1 = 0;
    u64 isDirectSunElevation : 1 = 0;
    u64 isDirectSunElevationClamp : 1 = 0;
    u64 isFog : 1 = 0;
    u64 isFogNear : 1 = 0;
    u64 isFogFar : 1 = 0;
    u64 isOverwriteVolumeFog : 1 = 0;
    u64 vfIsOverwriteLightScale : 1 = 0;
    u64 vfIsOverwriteDistanceDensity1 : 1 = 0;
    u64 vfIsOverwriteDistanceDensity2 : 1 = 0;
    u64 isEnableCharaLight : 1 = 0;
    u64 isEnableCharaLightMask : 1 = 0;
    u64 isEnableCharaLightSpecular : 1 = 0;
    u64 isEnableCharaLightSub : 1 = 0;
    u64 isOverwriteCharaLight : 1 = 0;
    u64 isOverwriteCharaLightSub : 1 = 0;
    u64 isEnableCharaLightSubSpecular : 1 = 0;
    u64 isOverwriteAddSpecLight : 1 = 0;
    u64 isOverwriteAddSpecLightIntens : 1 = 0;
    u64 isOverwriteAddSpecLightDir : 1 = 0;
    u64 isOverwriteAddSpecLightColor : 1 = 0;
    u64 isOverwriteBakeLight : 1 = 0;
    u64 isLocalDepthShadow : 1 = 0;
    u64 isLocalDepthShadowDir : 1 = 0;
    u64 isOverwriteLocalDepthShadowAO : 1 = 0;
    u64 isOverLDShadowPolygonOffset : 1 = 0;
    u64 isOverLDShadowFadeDist : 1 = 0;
    u64 isDemoLeavesShadowOverWrite : 1 = 0;
    u64 isEnableOverwriteVignetting : 1 = 0;
    u64 isEnableVignettingBlur : 1 = 0;
    u64 isEnableVignettingColor : 1 = 0;
    u64 isOverWriteNaviLight : 1 = 0;
    u64 isOverWriteBloom : 1 = 0;
    u64 isEnableParaFilter : 1 = 0;
    u64 isEnableSsaoMacroMode : 1 = 0;
};
static_assert(NN_OFFSETOF(BakedDemoPalette, localDepthShadowDir) == 0x70);
static_assert(NN_OFFSETOF(BakedDemoPalette, directSunAzimuth) == 0xac);
static_assert(NN_OFFSETOF(BakedDemoPalette, bloomClampedLuminanceOffset) == 0x17c);
static_assert(sizeof(BakedDemoPalette) == 0x188);

struct DemoPaletteResource {
    u8 reserved000[0x150] = {};
    const game::wm::ResDemoPalette* pParam = nullptr;   // +0x150
};
static_assert(NN_OFFSETOF(DemoPaletteResource, pParam) == 0x150);

struct DemoPaletteSource {
    const BakedDemoPalette* pBaked = nullptr;         // +0x000: null: the resource's
    const DemoPaletteResource* pResource = nullptr;   // +0x008
    sead::FixedSafeString<0x100> name;                // +0x010: empty: none
    nn::util::Float4 defaultColor{};                  // +0x120: with neither of the two

    const game::wm::ResDemoPalette* GetParam() const { return pResource != nullptr ? pResource->pParam : nullptr; }
    bool IsSet() const { return pBaked != nullptr || GetParam() != nullptr; }
    /// The settings with this name: baked ones, or with usesFile the file's (f_811f6b40, not ported)
    void Load(const sead::SafeString& settingsName, bool usesFile);
    void Clear();
};
static_assert(NN_OFFSETOF(DemoPaletteSource, defaultColor) == 0x120);
static_assert(sizeof(DemoPaletteSource) == 0x130);

}  // namespace gsys
