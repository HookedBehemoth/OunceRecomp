
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvPalette.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {

constexpr s32 IntensityValueIndex = EnvPaletteValue::CharaLightIntensity;   // the first light's

using Settings = DemoPaletteIndex;

/// A light's indices in the override settings
struct OverrideIndices {
    Settings intensityFlag;
    Settings colorFlag;
    Settings intensity;
    Settings color;
    Settings yaw;
    Settings pitch;
};
constexpr OverrideIndices LightOverrideIndices[CharaLightUpdater::LightCount] = {
    {Settings::IsEnableCharaLight, Settings::IsOverwriteCharaLight, Settings::CharaLightIntensity,
     Settings::CharaLightColor, Settings::CharaLightAzimuth, Settings::CharaLightElevation},
    {Settings::IsEnableCharaLightSub, Settings::IsOverwriteCharaLightSub, Settings::CharaLightSubIntensity,
     Settings::CharaLightSubColor, Settings::CharaLightSubAzimuth, Settings::CharaLightSubElevation},
    {},
};

EnvLight* FindLight(const EnvPlayer& player, u32 lightIndex) {
    const RmScene* pScene = player.pScene;
    if (pScene == nullptr || !NN_UTIL_HAS_ANY(pScene->renderFlags, EnvRenderFlag::ApplyRenderingMode)) return nullptr;
    const EnvLight* const lights[] = {pScene->lights.pChara, pScene->lights.pCharaSub, pScene->lights.pCharaFieldObj};
    if (lightIndex >= CharaLightUpdater::LightCount) return nullptr;
    return const_cast<EnvLight*>(lights[lightIndex]);
}

/// How far the measured exposure is from the palette's, as a part of the most it can be
f32 CalcExposureRatio(const SceneShadingAnalyzer& exposure) {
    const bool hasNegativeWeight = exposure.weightA < 0.0f || exposure.weightB < 0.0f;
    if (!hasNegativeWeight) return exposure.weightA == 0.0f && exposure.weightB == 0.0f ? 0.0f : 1.0f;
    return nn::util::math::fabs((exposure.baseEv - exposure.ev) / (exposure.weightB + exposure.weightA));
}

f32 CalcAutoExposureScale(const RmScene& scene) {
    const SceneShadingAnalyzerParam* pParam = scene.pShadingAnalyzer->pParamResource->pParam;
    const agl::utl::ParameterCurve& curve =
        pParam->CharaLightAutoExposureCurve();
    return CalcParameterCurve(curve, CalcExposureRatio(*scene.pShadingAnalyzer));
}

void SetColorAndDirection(EnvLightState* pLight, const nn::util::Float4& color, const nn::util::Float3& direction) {
    pLight->color = {color.x, color.y, color.z};
    pLight->colorW = color.w;
    pLight->direction = direction;
}

nn::util::Float4 GetColor(const EnvLightState& light) {
    return {light.color.x, light.color.y, light.color.z, light.colorW};
}

}  // namespace

void CharaLightUpdater::KeepApplied(const EnvLightState& light) {
    appliedColor = GetColor(light);
    appliedDirection = light.direction;
    appliedIntensity = light.intensity;
}

void CharaLightUpdater::Apply(const EnvPlayer& player) {
    f32 value = intensity;
    if (lightIndex < LightCount) value = pValues->Get(IntensityValueIndex + static_cast<s32>(lightIndex), 0);
    if (EnvLight* pLight = FindLight(player, lightIndex)) {
        pLight->intensity = CalcAutoExposureScale(*player.pScene) * value;
        if (isOverridden) SetColorAndDirection(pLight, color, direction);
        KeepApplied(*pLight);
        appliesColor = isOverridden;
        appliesIntensity = 1;
    }
    isOverridden = 0;
}

void CharaLightUpdater::ApplyOverride(const EnvPlayer& player) {
    EnvLight* pLight = FindLight(player, lightIndex);
    const bool starts = (isOverridden & 1) == 0;
    if (starts && pLight != nullptr) {
        color = GetColor(*pLight);
        direction = pLight->direction;
        intensity = pLight->intensity;
    }

    const OverrideIndices& indices = LightOverrideIndices[lightIndex < LightCount ? lightIndex : 0];
    nn::util::Float4 newColor = color;
    nn::util::Float3 newDirection = direction;
    f32 newIntensity = intensity;
    const bool setsColor = pOverrides->GetFlag(indices.colorFlag);
    if (setsColor) {
        const f32 yaw = pOverrides->GetValue(indices.yaw);
        const f32 pitch = pOverrides->GetValue(indices.pitch);
        newDirection = {-(nn::util::math::cos(pitch) * nn::util::math::sin(yaw)), -nn::util::math::sin(pitch), -(nn::util::math::cos(pitch) * nn::util::math::cos(yaw))};
        newColor = pOverrides->GetColor(indices.color);
        newIntensity = pOverrides->GetValue(indices.intensity);
    }
    const bool setsIntensity = pOverrides->GetFlag(indices.intensityFlag);

    if (pLight != nullptr) {
        pLight->intensity = setsIntensity ? CalcAutoExposureScale(*player.pScene) * newIntensity : 0.0f;
        if (setsColor) SetColorAndDirection(pLight, newColor, newDirection);
        KeepApplied(*pLight);
        appliesIntensity = setsIntensity;
        appliesColor = setsColor;
    }
    isOverridden = 1;
}

}  // namespace gsys
