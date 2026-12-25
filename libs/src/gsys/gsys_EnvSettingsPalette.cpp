#include "gsys/gsys_EnvPalette.h"

namespace gsys {

bool EnvSettings::HasFlag(s32 index) const {
    using Param = ResDemoPalette;
    using Result = EnvSettingsResult;
    const auto has06 = [this] { return HasGroup<&Param::IsFog>(Result::IsFog); };
    const auto has0c = [this] { return HasGroup<&Param::IsOverwriteVolumeFog>(Result::IsOverwriteVolumeFog); };
    const auto has34 = [this] { return HasGroup<&Param::IsOverwriteAddSpecLight>(Result::IsOverwriteAddSpecLight); };
    switch (index) {
    case EnvSettingsValue::IsDirectSunAzimuth:
        return HasGroup<&Param::IsDirectSunAzimuth>(Result::IsDirectSunAzimuth);
    case EnvSettingsValue::IsDirectSunElevation:
        return HasGroup<&Param::IsDirectSunElevation>(Result::IsDirectSunElevation);
    case EnvSettingsValue::IsDirectSunElevationClamp:
        return HasGroup<&Param::IsDirectSunElevationClamp>(Result::IsDirectSunElevationClamp);
    case EnvSettingsValue::IsFog:
        return has06();
    case EnvSettingsValue::IsFogNear:
        return has06() && HasGroup<&Param::IsFogNear>(Result::IsFogNear);
    case EnvSettingsValue::IsFogFar:
        return has06() && HasGroup<&Param::IsFogFar>(Result::IsFogFar);
    case EnvSettingsValue::IsOverwriteVolumeFog:
        return has0c();
    case EnvSettingsValue::VFIsOverwriteLightScale:
        return has0c() && HasGroup<&Param::VFIsOverwriteLightScale>(Result::VFIsOverwriteLightScale);
    case EnvSettingsValue::VFIsOverwriteDistanceDensity1:
        return has0c() && HasGroup<&Param::VFIsOverwriteDistanceDensity1>(Result::VFIsOverwriteDistanceDensity1);
    case EnvSettingsValue::VFIsOverwriteDistanceDensity2:
        return has0c() && HasGroup<&Param::VFIsOverwriteDistanceDensity2>(Result::VFIsOverwriteDistanceDensity2);
    case EnvSettingsValue::IsEnableCharaLight:
        return HasGroup<&Param::IsEnableCharaLight>(Result::IsEnableCharaLight);
    case EnvSettingsValue::IsEnableCharaLightMask:
        return HasGroup<&Param::IsEnableCharaLightMask>(Result::IsEnableCharaLightMask);
    case EnvSettingsValue::IsOverwriteCharaLight:
        return HasGroup<&Param::IsOverwriteCharaLight>(Result::IsOverwriteCharaLight);
    case EnvSettingsValue::IsEnableCharaLightSpecular:
        return HasGroup<&Param::IsEnableCharaLightSpecular>(Result::IsEnableCharaLightSpecular);
    case EnvSettingsValue::IsEnableCharaLightSub:
        return HasGroup<&Param::IsEnableCharaLightSub>(Result::IsEnableCharaLightSub);
    case EnvSettingsValue::IsOverwriteCharaLightSub:
        return HasGroup<&Param::IsOverwriteCharaLightSub>(Result::IsOverwriteCharaLightSub);
    case EnvSettingsValue::IsEnableCharaLightSubSpecular:
        return HasGroup<&Param::IsEnableCharaLightSubSpecular>(Result::IsEnableCharaLightSubSpecular);
    case EnvSettingsValue::IsOverwriteAddSpecLight:
        return has34();
    case EnvSettingsValue::IsOverwriteAddSpecLightIntens:
        return has34() && HasGroup<&Param::IsOverwriteAddSpecLightIntens>(Result::IsOverwriteAddSpecLightIntens);
    case EnvSettingsValue::IsOverwriteAddSpecLightDir:
        return has34() && HasGroup<&Param::IsOverwriteAddSpecLightDir>(Result::IsOverwriteAddSpecLightDir);
    case EnvSettingsValue::IsOverwriteAddSpecLightColor:
        return has34() && HasGroup<&Param::IsOverwriteAddSpecLightColor>(Result::IsOverwriteAddSpecLightColor);
    case EnvSettingsValue::IsOverwriteBakeLight:
        return HasGroup<&Param::IsOverwriteBakeLight>(Result::IsOverwriteBakeLight);
    case EnvSettingsValue::IsLocalDepthShadow:
        return HasGroup<&Param::IsLocalDepthShadow>(Result::IsLocalDepthShadow);
    case EnvSettingsValue::IsLocalDepthShadowDir:
        return HasGroup<&Param::IsLocalDepthShadowDir>(Result::IsLocalDepthShadowDir);
    case EnvSettingsValue::IsOverwriteLocalDepthShadowAO:
        return HasGroup<&Param::IsOverwriteLocalDepthShadowAO>(Result::IsOverwriteLocalDepthShadowAO);
    case EnvSettingsValue::IsOverLDShadowPolygonOffset:
        return HasGroup<&Param::IsOverLDShadowPolygonOffset>(Result::IsOverLDShadowPolygonOffset);
    case EnvSettingsValue::IsOverLDShadowFadeDist:
        return HasGroup<&Param::IsOverLDShadowFadeDist>(Result::IsOverLDShadowFadeDist);
    case EnvSettingsValue::IsDemoLeavesShadowOverWrite:
        return HasGroup<&Param::IsDemoLeavesShadowOverWrite>(Result::IsDemoLeavesShadowOverWrite);
    case EnvSettingsValue::IsEnableOverwriteVignetting:
        return HasGroup<&Param::IsEnableOverwriteVignetting>(Result::IsEnableOverwriteVignetting);
    case EnvSettingsValue::IsEnableVignettingBlur:
        return HasGroup<&Param::IsEnableVignettingBlur>(Result::IsEnableVignettingBlur);
    case EnvSettingsValue::IsEnableVignettingColor:
        return HasGroup<&Param::IsEnableVignettingColor>(Result::IsEnableVignettingColor);
    case EnvSettingsValue::IsOverWriteNaviLight:
        return HasGroup<&Param::IsOverWriteNaviLight>(Result::IsOverWriteNaviLight);
    case EnvSettingsValue::IsOverWriteBloom:
        return HasGroup<&Param::IsOverWriteBloom>(Result::IsOverWriteBloom);
    case EnvSettingsValue::IsEnableParaFilter:
        return HasGroup<&Param::IsEnableParaFilter>(Result::IsEnableParaFilter);
    case EnvSettingsValue::IsEnableSsaoMacroMode:
        return HasGroup<&Param::IsEnableSsaoMacroMode>(Result::IsEnableSsaoMacroMode);
    default:
        return false;
    }
}

template <const nn::util::Float4& (ResDemoPalette::*OfParam)() const>
nn::util::Float4 EnvSettings::GetColorOf(nn::util::Float4 EnvSettingsResult::*pOfResult) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    const ResDemoPalette* pParam = GetParam();
    if (pParam == nullptr) return defaultColor;
    return (pParam->*OfParam)();
}

template <const nn::util::Float3& (ResDemoPalette::*OfParam)() const>
nn::util::Float3 EnvSettings::GetVectorOf(nn::util::Float3 EnvSettingsResult::*pOfResult) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    const ResDemoPalette* pParam = GetParam();
    if (pParam == nullptr) return {};
    return (pParam->*OfParam)();
}

nn::util::Float4 EnvSettings::GetColor(s32 index) const {
    using Param = ResDemoPalette;
    switch (index) {
    case EnvSettingsValue::CharaLightColor:
        return GetColorOf<&Param::CharaLightColor>(&EnvSettingsResult::charaLightColor);
    case EnvSettingsValue::CharaLightSubColor:
        return GetColorOf<&Param::CharaLightSubColor>(&EnvSettingsResult::charaLightSubColor);
    case EnvSettingsValue::AddSpecLightColor:
        return GetColorOf<&Param::AddSpecLightColor>(&EnvSettingsResult::addSpecLightColor);
    case EnvSettingsValue::VignettingColor:
        return GetColorOf<&Param::VignettingColor>(&EnvSettingsResult::vignettingColor);
    case EnvSettingsValue::ParaFilterColor:
        return GetColorOf<&Param::ParaFilterColor>(&EnvSettingsResult::paraFilterColor);
    default:
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
}

nn::util::Float3 EnvSettings::GetVector(s32 index) const {
    using Param = ResDemoPalette;
    switch (index) {
    case EnvSettingsValue::AddSpecLightDir:
        return GetVectorOf<&Param::AddSpecLightDir>(&EnvSettingsResult::addSpecLightDir);
    case EnvSettingsValue::LocalDepthShadowDir:
        return GetVectorOf<&Param::LocalDepthShadowDir>(&EnvSettingsResult::localDepthShadowDir);
    case EnvSettingsValue::DemoLeavesShadowViewPos:
        return GetVectorOf<&Param::DemoLeavesShadowViewPos>(&EnvSettingsResult::demoLeavesShadowViewPos);
    case EnvSettingsValue::DemoLeavesShadowViewAt:
        return GetVectorOf<&Param::DemoLeavesShadowViewAt>(&EnvSettingsResult::demoLeavesShadowViewAt);
    default:
        return {};
    }
}

}  // namespace gsys
