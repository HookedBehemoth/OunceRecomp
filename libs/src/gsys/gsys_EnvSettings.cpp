#include "gsys/gsys_EnvValues.h"

namespace gsys {

bool EnvSettings::HasValue(s32 index) const {
    using Param = ResDemoPalette;
    using Result = EnvSettingsResult;
    switch (index) {
    case EnvSettingsValue::CharaLightIntensity:
    case EnvSettingsValue::CharaLightAzimuth:
    case EnvSettingsValue::CharaLightElevation:
    case EnvSettingsValue::CharaLightDampWidth:
        return HasGroup<&Param::IsOverwriteCharaLight>(Result::IsOverwriteCharaLight);
    case EnvSettingsValue::CharaLightSubIntensity:
    case EnvSettingsValue::CharaLightSubAzimuth:
    case EnvSettingsValue::CharaLightSubElevation:
        return HasGroup<&Param::IsOverwriteCharaLightSub>(Result::IsOverwriteCharaLightSub);
    case EnvSettingsValue::AddSpecLightIntensity:
        return HasGroup<&Param::IsOverwriteAddSpecLight>(Result::IsOverwriteAddSpecLight) &&
               HasGroup<&Param::IsOverwriteAddSpecLightIntens>(Result::IsOverwriteAddSpecLightIntens);
    case EnvSettingsValue::BakeLightCharaMulColorTemp:
    case EnvSettingsValue::BakeLightCharaMulColorTint:
    case EnvSettingsValue::BakeLightCharaMulColorScale:
        return HasGroup<&Param::IsOverwriteBakeLight>(Result::IsOverwriteBakeLight);
    case EnvSettingsValue::LocalDepthShadowBlurWidth:
    case EnvSettingsValue::LocalDepthShadowDensity:
    case EnvSettingsValue::LDShadowAOAffectRatioToSubChara:
        return HasGroup<&Param::IsLocalDepthShadow>(Result::IsLocalDepthShadow);
    case EnvSettingsValue::LocalDepthShadowAoModeRate:
        return HasGroup<&Param::IsOverwriteLocalDepthShadowAO>(Result::IsOverwriteLocalDepthShadowAO);
    case EnvSettingsValue::LDShadowPolyOffsetScale:
    case EnvSettingsValue::LDShadowPolyOffsetOffset:
        return HasGroup<&Param::IsOverLDShadowPolygonOffset>(Result::IsOverLDShadowPolygonOffset);
    case EnvSettingsValue::LDShadowFadeStartDist:
    case EnvSettingsValue::LDShadowFadeEndDist:
        return HasGroup<&Param::IsOverLDShadowFadeDist>(Result::IsOverLDShadowFadeDist);
    case EnvSettingsValue::VignettingRange:
    case EnvSettingsValue::VignettingGradationRange:
    case EnvSettingsValue::VignettingBlur:
        return HasGroup<&Param::IsEnableOverwriteVignetting>(Result::IsEnableOverwriteVignetting);
    case EnvSettingsValue::NaviLightIntensity:
        return HasGroup<&Param::IsOverWriteNaviLight>(Result::IsOverWriteNaviLight);
    case EnvSettingsValue::BloomThresholdOffset:
    case EnvSettingsValue::BloomIntensityScale:
    case EnvSettingsValue::BloomClampedLuminanceOffset:
        return HasGroup<&Param::IsOverWriteBloom>(Result::IsOverWriteBloom);
    default:
        return pResult != nullptr || (pResource != nullptr && pResource->pParam != nullptr);
    }
}

f32 EnvOverrideValues::Get(s32 index, u32) const {
    const bool hasNext = next.HasValue(index);
    const bool hasPrevious = previous.HasValue(index);
    if (!hasNext) return hasPrevious ? previous.GetValue(index) : 0.0f;
    if (!hasPrevious || blend >= 1.0f) return next.GetValue(index);
    if (blend <= 0.0f) return previous.GetValue(index);

    const f32 from = previous.GetValue(index);
    const f32 to = next.GetValue(index);
    return BlendEnvValues(GetEnvSettingsBlendType(index), from, to, blend);
}

}  // namespace gsys
