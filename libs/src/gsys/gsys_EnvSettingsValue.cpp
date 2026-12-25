#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_EnvValues.h"

namespace gsys {

template <f32 EnvSettingsParam::*OfParam>
f32 EnvSettings::GetValueOf(f32 EnvSettingsResult::*pOfResult) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    if (pResource == nullptr || pResource->pParam == nullptr) return 0.0f;
    return pResource->pParam->Inherited<OfParam>();
}

/// (the angles are degrees in the files, and radians for who asks)
f32 EnvSettings::GetValue(s32 index) const {
    using Param = EnvSettingsParam;
    using Result = EnvSettingsResult;
    switch (index) {
    case EnvSettingsValue::DirectSunAzimuth:
        return GetValueOf<&Param::directSunAzimuth>(&Result::directSunAzimuth) * DegreesToRadians;
    case EnvSettingsValue::DirectSunElevation:
        return GetValueOf<&Param::directSunElevation>(&Result::directSunElevation) * DegreesToRadians;
    case EnvSettingsValue::DirectSunElevationClamp:
        return GetValueOf<&Param::directSunElevationClamp>(&Result::directSunElevationClamp) * DegreesToRadians;
    case EnvSettingsValue::FogDensity:
        return GetValueOf<&Param::fogDensity>(&Result::fogDensity);
    case EnvSettingsValue::FogNear:
        return GetValueOf<&Param::fogNear>(&Result::fogNear);
    case EnvSettingsValue::FogFar:
        return GetValueOf<&Param::fogFar>(&Result::fogFar);
    case EnvSettingsValue::VFMainLightScale:
        return GetValueOf<&Param::vfMainLightScale>(&Result::vfMainLightScale);
    case EnvSettingsValue::VFProbeBakeLightScale:
        return GetValueOf<&Param::vfProbeBakeLightScale>(&Result::vfProbeBakeLightScale);
    case EnvSettingsValue::VFProbeSkyLightScale:
        return GetValueOf<&Param::vfProbeSkyLightScale>(&Result::vfProbeSkyLightScale);
    case EnvSettingsValue::VFProbeBounceLightScale:
        return GetValueOf<&Param::vfProbeBounceLightScale>(&Result::vfProbeBounceLightScale);
    case EnvSettingsValue::VFDynamicLightScale:
        return GetValueOf<&Param::vfDynamicLightScale>(&Result::vfDynamicLightScale);
    case EnvSettingsValue::VFDensityScale1:
        return GetValueOf<&Param::vfDensityScale1>(&Result::vfDensityScale1);
    case EnvSettingsValue::VFNearDensity1:
        return GetValueOf<&Param::vfNearDensity1>(&Result::vfNearDensity1);
    case EnvSettingsValue::VFNearFadeStart1:
        return GetValueOf<&Param::vfNearFadeStart1>(&Result::vfNearFadeStart1);
    case EnvSettingsValue::VFNearFadeEnd1:
        return GetValueOf<&Param::vfNearFadeEnd1>(&Result::vfNearFadeEnd1);
    case EnvSettingsValue::VFFarDensity1:
        return GetValueOf<&Param::vfFarDensity1>(&Result::vfFarDensity1);
    case EnvSettingsValue::VFFarFadeStart1:
        return GetValueOf<&Param::vfFarFadeStart1>(&Result::vfFarFadeStart1);
    case EnvSettingsValue::VFFarFadeEnd1:
        return GetValueOf<&Param::vfFarFadeEnd1>(&Result::vfFarFadeEnd1);
    case EnvSettingsValue::VFDensityScale2:
        return GetValueOf<&Param::vfDensityScale2>(&Result::vfDensityScale2);
    case EnvSettingsValue::VFNearDensity2:
        return GetValueOf<&Param::vfNearDensity2>(&Result::vfNearDensity2);
    case EnvSettingsValue::VFNearFadeStart2:
        return GetValueOf<&Param::vfNearFadeStart2>(&Result::vfNearFadeStart2);
    case EnvSettingsValue::VFNearFadeEnd2:
        return GetValueOf<&Param::vfNearFadeEnd2>(&Result::vfNearFadeEnd2);
    case EnvSettingsValue::VFFarDensity2:
        return GetValueOf<&Param::vfFarDensity2>(&Result::vfFarDensity2);
    case EnvSettingsValue::VFFarFadeStart2:
        return GetValueOf<&Param::vfFarFadeStart2>(&Result::vfFarFadeStart2);
    case EnvSettingsValue::VFFarFadeEnd2:
        return GetValueOf<&Param::vfFarFadeEnd2>(&Result::vfFarFadeEnd2);
    case EnvSettingsValue::ExposureCompensation:
        return GetValueOf<&Param::exposureCompensation>(&Result::exposureCompensation);
    case EnvSettingsValue::CharaLightIntensity:
        return GetValueOf<&Param::charaLightIntensity>(&Result::charaLightIntensity);
    case EnvSettingsValue::CharaLightAzimuth:
        return GetValueOf<&Param::charaLightAzimuth>(&Result::charaLightAzimuth) * DegreesToRadians;
    case EnvSettingsValue::CharaLightElevation:
        return GetValueOf<&Param::charaLightElevation>(&Result::charaLightElevation) * DegreesToRadians;
    case EnvSettingsValue::CharaLightDampWidth:
        return GetValueOf<&Param::charaLightDampWidth>(&Result::charaLightDampWidth);
    case EnvSettingsValue::CharaLightSubIntensity:
        return GetValueOf<&Param::charaLightSubIntensity>(&Result::charaLightSubIntensity);
    case EnvSettingsValue::CharaLightSubAzimuth:
        return GetValueOf<&Param::charaLightSubAzimuth>(&Result::charaLightSubAzimuth) * DegreesToRadians;
    case EnvSettingsValue::CharaLightSubElevation:
        return GetValueOf<&Param::charaLightSubElevation>(&Result::charaLightSubElevation) * DegreesToRadians;
    case EnvSettingsValue::AddSpecLightIntensity:
        return GetValueOf<&Param::addSpecLightIntensity>(&Result::addSpecLightIntensity);
    case EnvSettingsValue::BakeLightCharaMulColorTemp:
        return GetValueOf<&Param::bakeLightCharaMulColorTemp>(&Result::bakeLightCharaMulColorTemp);
    case EnvSettingsValue::BakeLightCharaMulColorTint:
        return GetValueOf<&Param::bakeLightCharaMulColorTint>(&Result::bakeLightCharaMulColorTint);
    case EnvSettingsValue::BakeLightCharaMulColorScale:
        return GetValueOf<&Param::bakeLightCharaMulColorScale>(&Result::bakeLightCharaMulColorScale);
    case EnvSettingsValue::LocalDepthShadowBlurWidth:
        return GetValueOf<&Param::localDepthShadowBlurWidth>(&Result::localDepthShadowBlurWidth);
    case EnvSettingsValue::LocalDepthShadowDensity:
        return GetValueOf<&Param::localDepthShadowDensity>(&Result::localDepthShadowDensity);
    case EnvSettingsValue::LocalDepthShadowAoModeRate:
        if (!HasGroup<&Param::isOverwriteLocalDepthShadowAO>(Result::IsOverwriteLocalDepthShadowAO)) return 0.0f;
        return GetValueOf<&Param::localDepthShadowAoModeRate>(&Result::localDepthShadowAoModeRate);
    case EnvSettingsValue::LDShadowPolyOffsetScale:
        return GetValueOf<&Param::ldShadowPolyOffsetScale>(&Result::ldShadowPolyOffsetScale);
    case EnvSettingsValue::LDShadowPolyOffsetOffset:
        return GetValueOf<&Param::ldShadowPolyOffsetOffset>(&Result::ldShadowPolyOffsetOffset);
    case EnvSettingsValue::LDShadowFadeStartDist:
        return GetValueOf<&Param::ldShadowFadeStartDist>(&Result::ldShadowFadeStartDist);
    case EnvSettingsValue::LDShadowFadeEndDist:
        return GetValueOf<&Param::ldShadowFadeEndDist>(&Result::ldShadowFadeEndDist);
    case EnvSettingsValue::LDShadowAOAffectRatioToSubChara:
        return GetValueOf<&Param::ldShadowAOAffectRatioToSubChara>(&Result::ldShadowAOAffectRatioToSubChara);
    case EnvSettingsValue::NoseShadowDeformRatio:
        return GetValueOf<&Param::noseShadowDeformRatio>(&Result::noseShadowDeformRatio);
    case EnvSettingsValue::VignettingRange:
        return GetValueOf<&Param::vignettingRange>(&Result::vignettingRange);
    case EnvSettingsValue::VignettingGradationRange:
        return GetValueOf<&Param::vignettingGradationRange>(&Result::vignettingGradationRange);
    case EnvSettingsValue::VignettingBlur:
        return GetValueOf<&Param::vignettingBlur>(&Result::vignettingBlur);
    case EnvSettingsValue::NaviLightIntensity:
        return GetValueOf<&Param::naviLightIntensity>(&Result::naviLightIntensity);
    case EnvSettingsValue::BloomThresholdOffset:
        return GetValueOf<&Param::bloomThresholdOffset>(&Result::bloomThresholdOffset);
    case EnvSettingsValue::BloomIntensityScale:
        return GetValueOf<&Param::bloomIntensityScale>(&Result::bloomIntensityScale);
    case EnvSettingsValue::BloomClampedLuminanceOffset:
        return GetValueOf<&Param::bloomClampedLuminanceOffset>(&Result::bloomClampedLuminanceOffset);
    default:
        return 0.0f;
    }
}

void EnvSettings::Clear() {
    pResult = nullptr;
    pResource = nullptr;
    name.clear();
}

void EnvOverrideValues::Set(const sead::SafeString& previousName, const sead::SafeString& nextName, f32 weight,
                       bool usesFile) {
    if (!next.IsSet() || !next.name.isEqual(nextName)) next.Load(nextName, usesFile);
    if (!previous.IsSet() || !previous.name.isEqual(previousName)) previous.Load(previousName, usesFile);
    blend = weight;
}

EnvBlendType GetEnvSettingsBlendType(s32 index) {
    const WmParamSet* pSet = WmParamSet::s_pInstance;
    const WmGlobalParam* pParam = pSet != nullptr ? pSet->FindGlobalParam() : nullptr;
    if (pParam == nullptr) return EnvBlendType::Linear;
    return pParam->Inherited<&WmGlobalParam::settingsBlendTypes>()
        .Get(static_cast<u32>(index));
}

}  // namespace gsys
