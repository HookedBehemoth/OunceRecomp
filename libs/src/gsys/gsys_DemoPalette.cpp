// The override settings: a demo's values on top of the scene's, blended between two of them.
#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_EnvPalette.h"

namespace gsys {

using nn::util::Float2;
using nn::util::Float3;
using nn::util::Float4;

void DemoPaletteSource::Clear() {
    pBaked = nullptr;
    pResource = nullptr;
    name.clear();
}

EnvBlendType GetDemoBlendType(DemoPaletteIndex index) {
    const WmParamSet* pSet = WmParamSet::s_pInstance;
    const WmGlobalParam* pParam = pSet != nullptr ? pSet->FindGlobalParam() : nullptr;
    if (pParam == nullptr) return EnvBlendType::Linear;
    return static_cast<EnvBlendType>(pParam->DemoLerpType().Get(static_cast<u32>(index)));
}

void EnvOverrideValues::Set(const sead::SafeString& previousName, const sead::SafeString& nextName, f32 weight,
                            bool usesFile) {
    if (!next.IsSet() || !next.name.isEqual(nextName)) next.Load(nextName, usesFile);
    if (!previous.IsSet() || !previous.name.isEqual(previousName)) previous.Load(previousName, usesFile);
    blend = weight;
}

f32 EnvOverrideValues::GetValue(Index index) const {
    switch (index) {
    case Index::CharaLightIntensity:
    case Index::CharaLightAzimuth:
    case Index::CharaLightElevation:
    case Index::CharaLightDampWidth:
        return BlendValue(index, next.IsOverwriteCharaLight(), previous.IsOverwriteCharaLight());
    case Index::CharaLightSubIntensity:
    case Index::CharaLightSubAzimuth:
    case Index::CharaLightSubElevation:
        return BlendValue(index, next.IsOverwriteCharaLightSub(), previous.IsOverwriteCharaLightSub());
    case Index::AddSpecLightIntensity:
        return BlendValue(index, next.IsOverwriteAddSpecLight() && next.IsOverwriteAddSpecLightIntens(),
                          previous.IsOverwriteAddSpecLight() && previous.IsOverwriteAddSpecLightIntens());
    case Index::BakeLightCharaMulColorTemp:
    case Index::BakeLightCharaMulColorTint:
    case Index::BakeLightCharaMulColorScale:
        return BlendValue(index, next.IsOverwriteBakeLight(), previous.IsOverwriteBakeLight());
    case Index::LocalDepthShadowBlurWidth:
    case Index::LocalDepthShadowDensity:
    case Index::LDShadowAOAffectRatioToSubChara:
        return BlendValue(index, next.IsLocalDepthShadow(), previous.IsLocalDepthShadow());
    case Index::LocalDepthShadowAoModeRate:
        return BlendValue(index, next.IsOverwriteLocalDepthShadowAO(), previous.IsOverwriteLocalDepthShadowAO());
    case Index::LDShadowPolyOffsetScale:
    case Index::LDShadowPolyOffsetOffset:
        return BlendValue(index, next.IsOverLDShadowPolygonOffset(), previous.IsOverLDShadowPolygonOffset());
    case Index::LDShadowFadeStartDist:
    case Index::LDShadowFadeEndDist:
        return BlendValue(index, next.IsOverLDShadowFadeDist(), previous.IsOverLDShadowFadeDist());
    case Index::VignettingRange:
    case Index::VignettingGradationRange:
    case Index::VignettingBlur:
        return BlendValue(index, next.IsEnableOverwriteVignetting(), previous.IsEnableOverwriteVignetting());
    case Index::NaviLightIntensity:
        return BlendValue(index, next.IsOverWriteNaviLight(), previous.IsOverWriteNaviLight());
    case Index::BloomThresholdOffset:
    case Index::BloomIntensityScale:
    case Index::BloomClampedLuminanceOffset:
        return BlendValue(index, next.IsOverWriteBloom(), previous.IsOverWriteBloom());
    default:
        return BlendValue(index, next.IsSet(), previous.IsSet());
    }
}

f32 EnvOverrideValues::BlendValue(Index index, bool hasNext, bool hasPrevious) const {
    if (!hasNext) return hasPrevious ? previous.GetValue(index) : 0.0f;
    if (!hasPrevious || blend >= 1.0f) return next.GetValue(index);
    if (blend <= 0.0f) return previous.GetValue(index);
    return BlendEnvValues(GetDemoBlendType(index), previous.GetValue(index), next.GetValue(index), blend);
}

Float4 EnvOverrideValues::GetColor(Index index) const {
    switch (index) {
    case Index::CharaLightColor:
        return BlendColor(index, Index::IsOverwriteCharaLight);
    case Index::CharaLightSubColor:
        return BlendColor(index, Index::IsOverwriteCharaLightSub);
    case Index::AddSpecLightColor:
        return BlendColor(index, Index::IsOverwriteAddSpecLightColor);
    case Index::VignettingColor:
        return BlendColor(index, Index::IsEnableOverwriteVignetting);
    case Index::ParaFilterColor:
        return BlendColor(index, Index::IsEnableParaFilter);
    default:
        return BlendColor(index, index);
    }
}

Float4 EnvOverrideValues::BlendColor(Index index, Index flag) const {
    const bool hasNext = next.GetFlag(flag);
    const bool hasPrevious = previous.GetFlag(flag);
    if (!hasNext) return hasPrevious ? previous.GetColor(index) : Float4{1.0f, 1.0f, 1.0f, 1.0f};
    if (!hasPrevious || blend >= 1.0f) return next.GetColor(index);
    if (blend <= 0.0f) return previous.GetColor(index);
    return BlendEnvColors(GetDemoBlendType(index), previous.GetColor(index), next.GetColor(index), blend);
}

Float3 EnvOverrideValues::GetVector(Index index) const {
    switch (index) {
    case Index::AddSpecLightDir:
        return BlendVector(index, next.GetFlag(Index::IsOverwriteAddSpecLightDir),
                           previous.GetFlag(Index::IsOverwriteAddSpecLightDir));
    case Index::LocalDepthShadowDir:
        // (not its own flag, IsLocalDepthShadowDir: who asks looks at that)
        return BlendVector(index, next.IsLocalDepthShadow(), previous.IsLocalDepthShadow());
    case Index::DemoLeavesShadowViewPos:
    case Index::DemoLeavesShadowViewAt:
        return BlendVector(index, true, true);
    default:
        return {};
    }
}

Float3 EnvOverrideValues::BlendVector(Index index, bool hasNext, bool hasPrevious) const {
    if (!hasNext) return hasPrevious ? previous.GetVector(index) : Float3{};
    if (!hasPrevious || blend >= 1.0f) return next.GetVector(index);
    if (blend <= 0.0f) return previous.GetVector(index);
    return BlendEnvVectors(GetDemoBlendType(index), previous.GetVector(index), next.GetVector(index), blend);
}

Float2 EnvOverrideValues::GetVector2(Index index) const {
    if (blend <= 0.0f) return previous.GetVector2(index);
    const Float2 to = next.GetVector2(index);
    if (blend >= 1.0f) return to;
    const Float2 from = previous.GetVector2(index);
    switch (GetDemoBlendType(index)) {
    case EnvBlendType::Linear:
        return {from.x + (to.x - from.x) * blend, from.y + (to.y - from.y) * blend};
    case EnvBlendType::Step:
        return blend <= 0.5f ? from : to;
    default:
        return to;
    }
}

s32 EnvOverrideValues::GetInt(Index index) const {
    if (blend <= 0.0f) return previous.GetInt(index);
    const s32 to = next.GetInt(index);
    if (blend >= 1.0f) return to;
    const s32 from = previous.GetInt(index);
    switch (GetDemoBlendType(index)) {
    case EnvBlendType::Linear:
        return static_cast<s32>(static_cast<f32>(from) + static_cast<f32>(to - from) * blend);
    case EnvBlendType::Step:
        return blend <= 0.5f ? from : to;
    default:
        return to;
    }
}

}  // namespace gsys
