#include "gsys/gsys_EnvPalette.h"

namespace gsys {

bool EnvSettings::HasFlag(s32 index) const {
    using Param = EnvSettingsParam;
    using Result = EnvSettingsResult;
    const auto has06 = [this] { return HasGroup<&Param::isFog>(Result::IsFog); };
    const auto has0c = [this] { return HasGroup<&Param::isOverwriteVolumeFog>(Result::IsOverwriteVolumeFog); };
    const auto has34 = [this] { return HasGroup<&Param::isOverwriteAddSpecLight>(Result::IsOverwriteAddSpecLight); };
    switch (index) {
    case EnvSettingsValue::IsDirectSunAzimuth:
        return HasGroup<&Param::isDirectSunAzimuth>(Result::IsDirectSunAzimuth);
    case EnvSettingsValue::IsDirectSunElevation:
        return HasGroup<&Param::isDirectSunElevation>(Result::IsDirectSunElevation);
    case EnvSettingsValue::IsDirectSunElevationClamp:
        return HasGroup<&Param::isDirectSunElevationClamp>(Result::IsDirectSunElevationClamp);
    case EnvSettingsValue::IsFog:
        return has06();
    case EnvSettingsValue::IsFogNear:
        return has06() && HasGroup<&Param::isFogNear>(Result::IsFogNear);
    case EnvSettingsValue::IsFogFar:
        return has06() && HasGroup<&Param::isFogFar>(Result::IsFogFar);
    case EnvSettingsValue::IsOverwriteVolumeFog:
        return has0c();
    case EnvSettingsValue::VFIsOverwriteLightScale:
        return has0c() && HasGroup<&Param::vfIsOverwriteLightScale>(Result::VFIsOverwriteLightScale);
    case EnvSettingsValue::VFIsOverwriteDistanceDensity1:
        return has0c() && HasGroup<&Param::vfIsOverwriteDistanceDensity1>(Result::VFIsOverwriteDistanceDensity1);
    case EnvSettingsValue::VFIsOverwriteDistanceDensity2:
        return has0c() && HasGroup<&Param::vfIsOverwriteDistanceDensity2>(Result::VFIsOverwriteDistanceDensity2);
    case EnvSettingsValue::IsEnableCharaLight:
        return HasGroup<&Param::isEnableCharaLight>(Result::IsEnableCharaLight);
    case EnvSettingsValue::IsEnableCharaLightMask:
        return HasGroup<&Param::isEnableCharaLightMask>(Result::IsEnableCharaLightMask);
    case EnvSettingsValue::IsOverwriteCharaLight:
        return HasGroup<&Param::isOverwriteCharaLight>(Result::IsOverwriteCharaLight);
    case EnvSettingsValue::IsEnableCharaLightSpecular:
        return HasGroup<&Param::isEnableCharaLightSpecular>(Result::IsEnableCharaLightSpecular);
    case EnvSettingsValue::IsEnableCharaLightSub:
        return HasGroup<&Param::isEnableCharaLightSub>(Result::IsEnableCharaLightSub);
    case EnvSettingsValue::IsOverwriteCharaLightSub:
        return HasGroup<&Param::isOverwriteCharaLightSub>(Result::IsOverwriteCharaLightSub);
    case EnvSettingsValue::IsEnableCharaLightSubSpecular:
        return HasGroup<&Param::isEnableCharaLightSubSpecular>(Result::IsEnableCharaLightSubSpecular);
    case EnvSettingsValue::IsOverwriteAddSpecLight:
        return has34();
    case EnvSettingsValue::IsOverwriteAddSpecLightIntens:
        return has34() && HasGroup<&Param::isOverwriteAddSpecLightIntens>(Result::IsOverwriteAddSpecLightIntens);
    case EnvSettingsValue::IsOverwriteAddSpecLightDir:
        return has34() && HasGroup<&Param::isOverwriteAddSpecLightDir>(Result::IsOverwriteAddSpecLightDir);
    case EnvSettingsValue::IsOverwriteAddSpecLightColor:
        return has34() && HasGroup<&Param::isOverwriteAddSpecLightColor>(Result::IsOverwriteAddSpecLightColor);
    case EnvSettingsValue::IsOverwriteBakeLight:
        return HasGroup<&Param::isOverwriteBakeLight>(Result::IsOverwriteBakeLight);
    case EnvSettingsValue::IsLocalDepthShadow:
        return HasGroup<&Param::isLocalDepthShadow>(Result::IsLocalDepthShadow);
    case EnvSettingsValue::IsLocalDepthShadowDir:
        return HasGroup<&Param::isLocalDepthShadowDir>(Result::IsLocalDepthShadowDir);
    case EnvSettingsValue::IsOverwriteLocalDepthShadowAO:
        return HasGroup<&Param::isOverwriteLocalDepthShadowAO>(Result::IsOverwriteLocalDepthShadowAO);
    case EnvSettingsValue::IsOverLDShadowPolygonOffset:
        return HasGroup<&Param::isOverLDShadowPolygonOffset>(Result::IsOverLDShadowPolygonOffset);
    case EnvSettingsValue::IsOverLDShadowFadeDist:
        return HasGroup<&Param::isOverLDShadowFadeDist>(Result::IsOverLDShadowFadeDist);
    case EnvSettingsValue::IsDemoLeavesShadowOverWrite:
        return HasGroup<&Param::isDemoLeavesShadowOverWrite>(Result::IsDemoLeavesShadowOverWrite);
    case EnvSettingsValue::IsEnableOverwriteVignetting:
        return HasGroup<&Param::isEnableOverwriteVignetting>(Result::IsEnableOverwriteVignetting);
    case EnvSettingsValue::IsEnableVignettingBlur:
        return HasGroup<&Param::isEnableVignettingBlur>(Result::IsEnableVignettingBlur);
    case EnvSettingsValue::IsEnableVignettingColor:
        return HasGroup<&Param::isEnableVignettingColor>(Result::IsEnableVignettingColor);
    case EnvSettingsValue::IsOverWriteNaviLight:
        return HasGroup<&Param::isOverWriteNaviLight>(Result::IsOverWriteNaviLight);
    case EnvSettingsValue::IsOverWriteBloom:
        return HasGroup<&Param::isOverWriteBloom>(Result::IsOverWriteBloom);
    case EnvSettingsValue::IsEnableParaFilter:
        return HasGroup<&Param::isEnableParaFilter>(Result::IsEnableParaFilter);
    case EnvSettingsValue::IsEnableSsaoMacroMode:
        return HasGroup<&Param::isEnableSsaoMacroMode>(Result::IsEnableSsaoMacroMode);
    default:
        return false;
    }
}

template <nn::util::Float4 EnvSettingsParam::*OfParam>
nn::util::Float4 EnvSettings::GetColorOf(nn::util::Float4 EnvSettingsResult::*pOfResult) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    const EnvSettingsParam* pParam = GetParam();
    if (pParam == nullptr) return defaultColor;
    return pParam->Inherited<OfParam>();
}

template <nn::util::Float3 EnvSettingsParam::*OfParam>
nn::util::Float3 EnvSettings::GetVectorOf(nn::util::Float3 EnvSettingsResult::*pOfResult) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    const EnvSettingsParam* pParam = GetParam();
    if (pParam == nullptr) return {};
    return pParam->Inherited<OfParam>();
}

nn::util::Float4 EnvSettings::GetColor(s32 index) const {
    using Param = EnvSettingsParam;
    using Color = nn::util::Float4;
    switch (index) {
    case EnvSettingsValue::CharaLightColor:
        return GetColorOf<&Param::charaLightColor>(&EnvSettingsResult::charaLightColor);
    case EnvSettingsValue::CharaLightSubColor:
        return GetColorOf<&Param::charaLightSubColor>(&EnvSettingsResult::charaLightSubColor);
    case EnvSettingsValue::AddSpecLightColor:
        return GetColorOf<&Param::addSpecLightColor>(&EnvSettingsResult::addSpecLightColor);
    case EnvSettingsValue::VignettingColor:
        return GetColorOf<&Param::vignettingColor>(&EnvSettingsResult::vignettingColor);
    case EnvSettingsValue::ParaFilterColor:
        return GetColorOf<&Param::paraFilterColor>(&EnvSettingsResult::paraFilterColor);
    default:
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
}

nn::util::Float3 EnvSettings::GetVector(s32 index) const {
    using Param = EnvSettingsParam;
    using Vector = nn::util::Float3;
    switch (index) {
    case EnvSettingsValue::AddSpecLightDir:
        return GetVectorOf<&Param::addSpecLightDir>(&EnvSettingsResult::addSpecLightDir);
    case EnvSettingsValue::LocalDepthShadowDir:
        return GetVectorOf<&Param::localDepthShadowDir>(&EnvSettingsResult::localDepthShadowDir);
    case EnvSettingsValue::DemoLeavesShadowViewPos:
        return GetVectorOf<&Param::demoLeavesShadowViewPos>(&EnvSettingsResult::demoLeavesShadowViewPos);
    case EnvSettingsValue::DemoLeavesShadowViewAt:
        return GetVectorOf<&Param::demoLeavesShadowViewAt>(&EnvSettingsResult::demoLeavesShadowViewAt);
    default:
        return {};
    }
}

}  // namespace gsys
