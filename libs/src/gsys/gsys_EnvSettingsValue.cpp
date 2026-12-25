#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_EnvValues.h"

namespace gsys {

template <const f32& (ResDemoPalette::*OfParam)() const>
f32 EnvSettings::GetValueOf(f32 EnvSettingsResult::*pOfResult) const {
    if (pResult != nullptr) return pResult->*pOfResult;
    if (pResource == nullptr || pResource->pParam == nullptr) return 0.0f;
    return (pResource->pParam->*OfParam)();
}

/// (the angles are degrees in the files, and radians for who asks)
f32 EnvSettings::GetValue(s32 index) const {
    using Param = ResDemoPalette;
    using Result = EnvSettingsResult;
    switch (index) {
    case EnvSettingsValue::DirectSunAzimuth:
        return GetValueOf<&Param::DirectSunAzimuth>(&Result::directSunAzimuth) * DegreesToRadians;
    case EnvSettingsValue::DirectSunElevation:
        return GetValueOf<&Param::DirectSunElevation>(&Result::directSunElevation) * DegreesToRadians;
    case EnvSettingsValue::DirectSunElevationClamp:
        return GetValueOf<&Param::DirectSunElevationClamp>(&Result::directSunElevationClamp) * DegreesToRadians;
    case EnvSettingsValue::FogDensity:
        return GetValueOf<&Param::FogDensity>(&Result::fogDensity);
    case EnvSettingsValue::FogNear:
        return GetValueOf<&Param::FogNear>(&Result::fogNear);
    case EnvSettingsValue::FogFar:
        return GetValueOf<&Param::FogFar>(&Result::fogFar);
    case EnvSettingsValue::VFMainLightScale:
        return GetValueOf<&Param::VFMainLightScale>(&Result::vfMainLightScale);
    case EnvSettingsValue::VFProbeBakeLightScale:
        return GetValueOf<&Param::VFProbeBakeLightScale>(&Result::vfProbeBakeLightScale);
    case EnvSettingsValue::VFProbeSkyLightScale:
        return GetValueOf<&Param::VFProbeSkyLightScale>(&Result::vfProbeSkyLightScale);
    case EnvSettingsValue::VFProbeBounceLightScale:
        return GetValueOf<&Param::VFProbeBounceLightScale>(&Result::vfProbeBounceLightScale);
    case EnvSettingsValue::VFDynamicLightScale:
        return GetValueOf<&Param::VFDynamicLightScale>(&Result::vfDynamicLightScale);
    case EnvSettingsValue::VFDensityScale1:
        return GetValueOf<&Param::VFDensityScale1>(&Result::vfDensityScale1);
    case EnvSettingsValue::VFNearDensity1:
        return GetValueOf<&Param::VFNearDensity1>(&Result::vfNearDensity1);
    case EnvSettingsValue::VFNearFadeStart1:
        return GetValueOf<&Param::VFNearFadeStart1>(&Result::vfNearFadeStart1);
    case EnvSettingsValue::VFNearFadeEnd1:
        return GetValueOf<&Param::VFNearFadeEnd1>(&Result::vfNearFadeEnd1);
    case EnvSettingsValue::VFFarDensity1:
        return GetValueOf<&Param::VFFarDensity1>(&Result::vfFarDensity1);
    case EnvSettingsValue::VFFarFadeStart1:
        return GetValueOf<&Param::VFFarFadeStart1>(&Result::vfFarFadeStart1);
    case EnvSettingsValue::VFFarFadeEnd1:
        return GetValueOf<&Param::VFFarFadeEnd1>(&Result::vfFarFadeEnd1);
    case EnvSettingsValue::VFDensityScale2:
        return GetValueOf<&Param::VFDensityScale2>(&Result::vfDensityScale2);
    case EnvSettingsValue::VFNearDensity2:
        return GetValueOf<&Param::VFNearDensity2>(&Result::vfNearDensity2);
    case EnvSettingsValue::VFNearFadeStart2:
        return GetValueOf<&Param::VFNearFadeStart2>(&Result::vfNearFadeStart2);
    case EnvSettingsValue::VFNearFadeEnd2:
        return GetValueOf<&Param::VFNearFadeEnd2>(&Result::vfNearFadeEnd2);
    case EnvSettingsValue::VFFarDensity2:
        return GetValueOf<&Param::VFFarDensity2>(&Result::vfFarDensity2);
    case EnvSettingsValue::VFFarFadeStart2:
        return GetValueOf<&Param::VFFarFadeStart2>(&Result::vfFarFadeStart2);
    case EnvSettingsValue::VFFarFadeEnd2:
        return GetValueOf<&Param::VFFarFadeEnd2>(&Result::vfFarFadeEnd2);
    case EnvSettingsValue::ExposureCompensation:
        return GetValueOf<&Param::ExposureCompensation>(&Result::exposureCompensation);
    case EnvSettingsValue::CharaLightIntensity:
        return GetValueOf<&Param::CharaLightIntensity>(&Result::charaLightIntensity);
    case EnvSettingsValue::CharaLightAzimuth:
        return GetValueOf<&Param::CharaLightAzimuth>(&Result::charaLightAzimuth) * DegreesToRadians;
    case EnvSettingsValue::CharaLightElevation:
        return GetValueOf<&Param::CharaLightElevation>(&Result::charaLightElevation) * DegreesToRadians;
    case EnvSettingsValue::CharaLightDampWidth:
        return GetValueOf<&Param::CharaLightDampWidth>(&Result::charaLightDampWidth);
    case EnvSettingsValue::CharaLightSubIntensity:
        return GetValueOf<&Param::CharaLightSubIntensity>(&Result::charaLightSubIntensity);
    case EnvSettingsValue::CharaLightSubAzimuth:
        return GetValueOf<&Param::CharaLightSubAzimuth>(&Result::charaLightSubAzimuth) * DegreesToRadians;
    case EnvSettingsValue::CharaLightSubElevation:
        return GetValueOf<&Param::CharaLightSubElevation>(&Result::charaLightSubElevation) * DegreesToRadians;
    case EnvSettingsValue::AddSpecLightIntensity:
        return GetValueOf<&Param::AddSpecLightIntensity>(&Result::addSpecLightIntensity);
    case EnvSettingsValue::BakeLightCharaMulColorTemp:
        return GetValueOf<&Param::BakeLightCharaMulColorTemp>(&Result::bakeLightCharaMulColorTemp);
    case EnvSettingsValue::BakeLightCharaMulColorTint:
        return GetValueOf<&Param::BakeLightCharaMulColorTint>(&Result::bakeLightCharaMulColorTint);
    case EnvSettingsValue::BakeLightCharaMulColorScale:
        return GetValueOf<&Param::BakeLightCharaMulColorScale>(&Result::bakeLightCharaMulColorScale);
    case EnvSettingsValue::LocalDepthShadowBlurWidth:
        return GetValueOf<&Param::LocalDepthShadowBlurWidth>(&Result::localDepthShadowBlurWidth);
    case EnvSettingsValue::LocalDepthShadowDensity:
        return GetValueOf<&Param::LocalDepthShadowDensity>(&Result::localDepthShadowDensity);
    case EnvSettingsValue::LocalDepthShadowAoModeRate:
        if (!HasGroup<&Param::IsOverwriteLocalDepthShadowAO>(Result::IsOverwriteLocalDepthShadowAO)) return 0.0f;
        return GetValueOf<&Param::LocalDepthShadowAoModeRate>(&Result::localDepthShadowAoModeRate);
    case EnvSettingsValue::LDShadowPolyOffsetScale:
        return GetValueOf<&Param::LDShadowPolyOffsetScale>(&Result::ldShadowPolyOffsetScale);
    case EnvSettingsValue::LDShadowPolyOffsetOffset:
        return GetValueOf<&Param::LDShadowPolyOffsetOffset>(&Result::ldShadowPolyOffsetOffset);
    case EnvSettingsValue::LDShadowFadeStartDist:
        return GetValueOf<&Param::LDShadowFadeStartDist>(&Result::ldShadowFadeStartDist);
    case EnvSettingsValue::LDShadowFadeEndDist:
        return GetValueOf<&Param::LDShadowFadeEndDist>(&Result::ldShadowFadeEndDist);
    case EnvSettingsValue::LDShadowAOAffectRatioToSubChara:
        return GetValueOf<&Param::LDShadowAOAffectRatioToSubChara>(&Result::ldShadowAOAffectRatioToSubChara);
    case EnvSettingsValue::NoseShadowDeformRatio:
        return GetValueOf<&Param::NoseShadowDeformRatio>(&Result::noseShadowDeformRatio);
    case EnvSettingsValue::VignettingRange:
        return GetValueOf<&Param::VignettingRange>(&Result::vignettingRange);
    case EnvSettingsValue::VignettingGradationRange:
        return GetValueOf<&Param::VignettingGradationRange>(&Result::vignettingGradationRange);
    case EnvSettingsValue::VignettingBlur:
        return GetValueOf<&Param::VignettingBlur>(&Result::vignettingBlur);
    case EnvSettingsValue::NaviLightIntensity:
        return GetValueOf<&Param::NaviLightIntensity>(&Result::naviLightIntensity);
    case EnvSettingsValue::BloomThresholdOffset:
        return GetValueOf<&Param::BloomThresholdOffset>(&Result::bloomThresholdOffset);
    case EnvSettingsValue::BloomIntensityScale:
        return GetValueOf<&Param::BloomIntensityScale>(&Result::bloomIntensityScale);
    case EnvSettingsValue::BloomClampedLuminanceOffset:
        return GetValueOf<&Param::BloomClampedLuminanceOffset>(&Result::bloomClampedLuminanceOffset);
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
    return static_cast<EnvBlendType>(pParam->DemoLerpType().Get(static_cast<u32>(index)));
}

}  // namespace gsys
