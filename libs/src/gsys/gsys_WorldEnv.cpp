#include "gsys/gsys_WorldEnv.h"
#include "nn/util/util_MinMax.h"

#include <algorithm>
#include <bit>
#include <iterator>

#include "agl/agl_CubeMap.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace Palette = EnvPaletteValue;
namespace Settings = EnvSettingsValue;

const agl::utl::ParameterTypeId VolumeFogNoiseParamTypeId{};
const agl::utl::ParameterTypeId WorldParamTypeId{};

namespace {

constexpr f32 DefaultKelvin = 6500.0f;

/// The scene when the world may write to it
RmScene* GetActiveScene(const EnvPlayer& player) {
    RmScene* pScene = player.pScene;
    if (pScene == nullptr || !NN_UTIL_HAS_ANY(pScene->renderFlags, EnvRenderFlag::ApplyRenderingMode)) return nullptr;
    return pScene;
}

/// A vector's direction (0 for a tiny one; a vector too long to measure is made shorter first)
nn::util::Float3 CalcDirection(nn::util::Float3 v) {
    const auto getLength = [](const nn::util::Float3& a) { return nn::util::math::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); };
    f32 length = getLength(v);
    if (length <= 9.0949472e-14f) return {0.0f, 0.0f, 0.0f};
    if (nn::util::math::isinf(length)) {
        constexpr f32 Shorter = 3.1298223e-20f;
        v = {v.x * Shorter, v.y * Shorter, v.z * Shorter};
        length = getLength(v);
    }
    const f32 scale = 1.0f / length;
    return {v.x * scale, v.y * scale, v.z * scale};
}

/// Keeps a value that is put to use (NaN as 0); whether it is another one than before
bool UpdateApplied(f32& applied, f32 value) {
    if (value == applied) return false;
    applied = nn::util::math::isnan(value) ? 0.0f : value;
    return true;
}

f32 Lerp(f32 from, f32 to, f32 t) { return from + (to - from) * t; }
}

bool WorldEnv::HasOverrides() const {
    const auto isSet = [](const EnvSettings& settings) {
        return settings.pResult != nullptr || (settings.pResource != nullptr && settings.pResource->pParam != nullptr);
    };
    return isSet(overrideValues.next) || isSet(overrideValues.previous);
}

void WorldEnv::ApplyExposure() {
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr) return;
    SetSceneExposure(*pScene, adjustedExposure, exposureScale, baseExposureScale, false);

    WorldCa8& object = *static_cast<WorldCa8*>(pScene->pCa8);
    const f32 value = values.Get(Palette::HighlightsContrast, 0);
    object.highlightsThreshold = values.Get(Palette::HighlightsThreshold, 0);
    object.highlightsContrast = value;
    object.flags = !(nn::util::math::fabs(value - 1.0f) <= 1.1920929e-07f);
}

void WorldEnv::ApplyMainLight(EnvLightState& light, WorldManager& manager) {
    light.direction = mainLight.direction;

    const f32 t = nn::util::Clamp(lightning, 0.0f, 1.0f);
    light.color.x = Lerp(mainLight.color.x, lightningColor.x, t);
    light.color.y = Lerp(mainLight.color.y, lightningColor.y, t);
    light.color.z = Lerp(mainLight.color.z, lightningColor.z, t);
    light.colorW = Lerp(mainLight.color.w, lightningColor.w, t);

    f32 intensity = mainLight.intensity;
    if (lightning > 0.0f) {
        const f32 flicker = manager.random.GetF32() * nn::util::Max(6.0f - intensity, 0.0f);
        intensity += lightning * (lightning * flicker + 12.0f);
    }
    light.intensity = intensity;
}

void WorldEnv::ApplyCharaLights(const EnvPlayer& player) {
    // (the third one has no override)
    for (u32 i = 0; i < CharaLightUpdater::LightCount; i++) {
        if (i < 2 && HasOverrides()) {
            charaLights[i].ApplyOverride(player);
        } else {
            charaLights[i].Apply(player);
        }
    }
}

void WorldEnv::ApplyCharaLightFlags(RmScene& scene, const RmRoot& root) {
    bool isOff = false;
    switch (characterLightMode) {
    case LightMode::Off:
        isOff = true;
        break;
    case LightMode::On:
        break;
    default:
        isOff = !HasOverrides() || (overrideValues.HasFlag(Settings::IsEnableCharaLight) &&
                                    overrideValues.HasFlag(Settings::IsEnableCharaLightMask));
        break;
    }
    if (*root.ppMainScene != nullptr) scene.unkD94 = isOff ? 0.0f : 1.0f;

    if (!HasOverrides()) {
        scene.enableCharaLightSpecular = 0.0f;
        scene.enableCharaLightSubSpecular = 1.0f;
        scene.overridesCharaLightDampWidth = 0;
        return;
    }
    scene.enableCharaLightSpecular = overrideValues.HasFlag(Settings::IsEnableCharaLightSpecular) ? 1.0f : 0.0f;
    scene.enableCharaLightSubSpecular = overrideValues.HasFlag(Settings::IsEnableCharaLightSubSpecular) ? 1.0f : 0.0f;
    scene.overridesCharaLightDampWidth = overrideValues.HasFlag(Settings::IsOverwriteCharaLight);
    if (scene.overridesCharaLightDampWidth)
        scene.charaLightDampWidth = overrideValues.Get(Settings::CharaLightDampWidth, 0);
}

void SetSceneLightTemperature(RmScene& scene, f32 kelvin, f32 tint, f32 scale) {
    if (scene.lightKelvin == kelvin && scene.lightTint == tint && scene.lightScale == scale) return;
    scene.lightKelvin = kelvin;
    scene.lightTint = tint;
    scene.lightScale = scale;
    const nn::util::Float4 color = CalcColorTemperature(kelvin, tint);
    scene.lightColor = {color.x * scale, color.y * scale, color.z * scale, 1.0f};
}

void WorldEnv::ApplyLightColor(RmScene& scene) {
    if (HasOverrides() && overrideValues.HasFlag(Settings::IsOverwriteBakeLight)) {
        SetSceneLightTemperature(scene, overrideValues.Get(Settings::BakeLightCharaMulColorTemp, 0),
                                 overrideValues.Get(Settings::BakeLightCharaMulColorTint, 0),
                                 overrideValues.Get(Settings::BakeLightCharaMulColorScale, 0));
    } else {
        SetSceneLightTemperature(scene, DefaultKelvin, 0.0f, 1.0f);
    }
}

void WorldEnv::ApplyAmbient(RmScene& scene) {
    const f32 exposureRatio = exposureScale / baseExposureScale;
    const f32 diffuse =
        (NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::OwnDiffuseAmbient) ? ownDiffuseAmbient
         : values.Get(Palette::AmbientIntensity, 0)) *
        exposureRatio;
    if (UpdateApplied(appliedDiffuseAmbient, diffuse)) SetDiffuseAmbientIntensity(scene, diffuse);
    const f32 specular = values.Get(Palette::SpecularIntensity, 0) * exposureRatio;
    if (UpdateApplied(appliedSpecularAmbient, specular)) SetSpecularAmbientIntensity(scene, specular);

    const nn::util::Float4 tint = values.GetColor(Palette::CubeMapAmbientColor, 0);
    scene.pShadingAnalyzer->tintColor = {tint.x * tint.w, tint.y * tint.w, tint.z * tint.w, 1.0f};
}

void WorldEnv::ApplyHemisphere(RmScene& scene) {
    scene.directionalLightBounceScale = values.Get(Palette::DirectionalLightBounceScale, 0);
    scene.skyLightBounceScale = values.Get(Palette::SkyLightBounceScale, 0);
    scene.skyLightAdhocScale = values.Get(Palette::SkyLightAdhocScale, 0);

    const nn::util::Float4 colors[2] = {values.GetColor(Palette::HemiLightColorTop, 0),
                                        values.GetColor(Palette::HemiLightColorBottom, 0)};
    f32 scale = values.Get(Palette::HemiLightIntensity, 0);
    if (values.GetFlag(Palette::HemiLightIsEnableExposureLink, 0)) scale *= exposureScale;
    for (s32 i = 0; i < 2; i++) {
        scene.hemisphereColors[i] = {colors[i].x * scale, colors[i].y * scale, colors[i].z * scale, colors[i].w * scale};
    }
}

void WorldEnv::ApplyBlendedLight(RmScene& scene, EnvLight& light) {
    f32 intensity = values.Get(Palette::AddSpecLightIntensity, 0);
    nn::util::Float4 color{1.0f, 1.0f, 1.0f, 1.0f};
    nn::util::Float3 direction{0.0f, 0.0f, 1.0f};
    bool hasDirection = false;
    if (HasOverrides()) {
        if (overrideValues.HasFlag(Settings::IsOverwriteAddSpecLightIntens))
            intensity = overrideValues.Get(Settings::AddSpecLightIntensity, 0);
        if (overrideValues.HasFlag(Settings::IsOverwriteAddSpecLightColor))
            color = overrideValues.GetColor(Settings::AddSpecLightColor);
        hasDirection = overrideValues.HasFlag(Settings::IsOverwriteAddSpecLightDir);
        if (hasDirection) direction = overrideValues.GetVector(Settings::AddSpecLightDir);
    }
    light.intensity = intensity;
    light.color = {color.x, color.y, color.z};
    light.colorW = color.w;
    scene.lightDirectionOverride = direction;
    scene.overrideLightDirection = hasDirection;
}

void WorldEnv::ApplyLights() {
    const EnvPlayer& player = *s_pEnvPlayer;
    RmScene* pScene = GetActiveScene(player);
    if (pScene == nullptr) return;

    if (auto* pLight = const_cast<EnvLightState*>(pScene->lights.pMain)) ApplyMainLight(*pLight, *s_pWorldManager);
    ApplyCharaLights(player);
    if (RmScene* pActive = GetActiveScene(player)) ApplyCharaLightFlags(*pActive, *s_pRmRoot);
    ApplyLightColor(*pScene);
    ApplyAmbient(*pScene);
    ApplyHemisphere(*pScene);

    *s_pRainRate = overrideValues.HasFlag(Settings::IsOverWriteNaviLight)
                       ? overrideValues.Get(Settings::NaviLightIntensity, 0)
                       : 1.0f;
    if (auto* pLight = const_cast<EnvLight*>(pScene->lights.pAddSpec)) ApplyBlendedLight(*pScene, *pLight);
}

void WorldEnv::ApplySkyFog() {
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr || pScene->pSkyFog == nullptr) return;
    EnvSkyFog& fog = *pScene->pSkyFog;
    // (the limits are blended to as the fog's color is)
    const auto limit = [this](f32 value, f32 limited) {
        if (skyFogLimit <= 0.0f) return value;
        if (skyFogLimit >= 1.0f) return limited;
        return BlendEnvValues(GetEnvBlendType(Palette::FogColor), value, limited, skyFogLimit);
    };

    nn::util::Float4 color = values.GetColor(Palette::FogColor, 0);
    if (skyFogOverride > 0.0f) {
        const f32 t = nn::util::Min(skyFogOverride, 1.0f);
        color = {Lerp(color.x, 0.499f, t), Lerp(color.y, 0.935f, t), Lerp(color.z, 0.792f, t), Lerp(color.w, 0.3f, t)};
    }
    f32 density = limit(color.w, nn::util::Min(color.w, skyFogMaxDensity));
    if (overrideValues.HasFlag(Settings::IsFog)) density = overrideValues.Get(Settings::FogDensity, 0);
    if (NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::NoFog)) density = 0.0f;
    fog.color = {color.x, color.y, color.z, density};

    f32 start = values.Get(Palette::FogStart, 0);
    if (skyFogOverride > 0.0f) start = Lerp(start, -25.0f, skyFogOverride);
    fog.start = limit(start, nn::util::Max(start, skyFogMinStart));

    f32 end = values.Get(Palette::FogEnd, 0);
    if (skyFogOverride > 0.0f) end = Lerp(end, 600.0f, skyFogOverride);
    fog.end = limit(end, nn::util::Max(end, skyFogMinEnd));

    pScene->cubeMapFogDensityScale = nn::util::math::fmax(values.Get(Palette::CubeMapFogDensityScale, 0), 0.001f);
}

void WorldEnv::SetVolumeFogNoise(VolumeFogRecord& record) const {
    record.usesNoise[0] = pParamResource->pParam->Inherited<&WorldParam::volumeFogEnableNoise>();
    if (record.usesNoise[0] != 1) return;

    using Param = VolumeFogNoiseParam;
    const Param* pParam = pParamResource->pParam->Inherited<&WorldParam::pVolumeFogNoise>();
    record.noises[0] = {pParam->Inherited<&Param::noise1Scale>(),
                        pParam->Inherited<&Param::noise1Velocity>(),
                        pParam->Inherited<&Param::noise1Strength>(),
                        pParam->Inherited<&Param::noise1Cutoff>()};
    record.noises[1] = {pParam->Inherited<&Param::noise2Scale>(),
                        pParam->Inherited<&Param::noise2Velocity>(),
                        pParam->Inherited<&Param::noise2Strength>(),
                        pParam->Inherited<&Param::noise2Cutoff>()};
    record.windScale = pParam->Inherited<&Param::windScale>();
}

void WorldEnv::SetVolumeFogSets(VolumeFogRecord& record) {
    constexpr s32 EnableFog[] = {Palette::VolumeFogEnableFog1, Palette::VolumeFogEnableFog2};
    for (s32 i = 0; i < VolumeFogRecord::SetCount; i++) {
        record.sets[i].isEnabled = values.GetFlag(EnableFog[i], 0);
        if (record.sets[i].isEnabled) FillVolumeFogSet(&record.sets[i], *this, i);
    }

    // (the override settings' values, from the first one's index on)
    const auto setDistances = [this](EnvFogRecord& set, s32 first) {
        set.nearDensity = overrideValues.Get(first, 0);
        set.nearFadeStart = overrideValues.Get(first + 1, 0);
        set.nearFadeEnd = overrideValues.Get(first + 2, 0);
        set.farDensity = overrideValues.Get(first + 3, 0);
        set.farFadeStart = overrideValues.Get(first + 4, 0);
        set.farFadeEnd = overrideValues.Get(first + 5, 0);
    };
    if (overrideValues.HasFlag(Settings::VFIsOverwriteLightScale)) {
        record.sets[0].densityScale = overrideValues.Get(Settings::VFDensityScale1, 0);
        record.sets[1].densityScale = overrideValues.Get(Settings::VFDensityScale2, 0);
    }
    if (overrideValues.HasFlag(Settings::VFIsOverwriteDistanceDensity1))
        setDistances(record.sets[0], Settings::VFNearDensity1);
    if (overrideValues.HasFlag(Settings::VFIsOverwriteDistanceDensity2))
        setDistances(record.sets[1], Settings::VFNearDensity2);
}

void WorldEnv::ApplyVolumeFog() {
    const RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr) return;
    EnvVolumeFog& fog = *pScene->pVolumeFog;

    const bool isOn = values.GetFlag(Palette::VolumeFogIsEnabled, 0) &&
        !NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::NoVolumeFog);
    if (isOn) {
        fog.flags = fog.flags & ~EnvVolumeFogFlag::Off;
        fog.clearsScatterFog = values.GetFlag(Palette::VolumeFogDisableScatterFog, 0);
        fog.startDistance = pParamResource->pParam->Inherited<&WorldParam::volumeFogStartDistance>();
        fog.endDistance = pParamResource->pParam->Inherited<&WorldParam::volumeFogEndDistance>();
        fog.usesFixedZPower =
            pParamResource->pParam->Inherited<&WorldParam::volumeFogEnableConstantZPow>();
        fog.fixedZPower = pParamResource->pParam->Inherited<&WorldParam::volumeFogConstantZPow>();

        // the lights' scales: the main light, the probes' baked, sky and bounced light, the dynamic lights
        const bool isOverridden = overrideValues.HasFlag(Settings::VFIsOverwriteLightScale);
        const auto getScale = [&](s32 index, s32 overrideIndex) {
            return isOverridden ? overrideValues.Get(overrideIndex, 0) : values.Get(index, 0);
        };
        fog.mainLightScale = getScale(Palette::VolumeFogMainLightScale, Settings::VFMainLightScale);
        fog.probeLightScales = {getScale(Palette::VolumeFogProbeBakeLightScale, Settings::VFProbeBakeLightScale),
                       getScale(Palette::VolumeFogProbeSkyLightScale, Settings::VFProbeSkyLightScale),
                       getScale(Palette::VolumeFogProbeBounceLightScale, Settings::VFProbeBounceLightScale),
                       getScale(Palette::VolumeFogDynamicLightScale, Settings::VFDynamicLightScale)};
        fog.modelVisibilityScale = values.Get(Palette::VolumeFogModelVisibilityScale, 0);

        fog.sceneRecord.SetDefaults();
        SetVolumeFogNoise(fog.sceneRecord);
        SetVolumeFogSets(fog.sceneRecord);
    } else {
        fog.flags = fog.flags | EnvVolumeFogFlag::Off;
        fog.clearsScatterFog = 0;
        fog.startDistance = 1.0f;
        fog.endDistance = 200.0f;
        fog.usesFixedZPower = 0;
        fog.fixedZPower = 1.0f;
        fog.mainLightScale = 1.0f;
        fog.probeLightScales = {1.0f, 1.0f, 1.0f, 1.0f};
        fog.modelVisibilityScale = 1.0f;
    }
    fog.clearsAdhocFog = isOn;
    fog.unk1276 = isOn;
    fog.usesOwnLightColor = 0;
    fog.nearRatioThreshold = 0.4f;
    fog.nearDistance = 15.0f;
    fog.ownLightColor = {1.0f, 1.0f, 1.0f};
    fog.unk1284 = 1.0f;
    fog.resScaleMode1 = pParamResource->pParam->Inherited<&WorldParam::volumeFogResScaleConsole>();
    fog.resScaleDefault = pParamResource->pParam->Inherited<&WorldParam::volumeFogResScaleHandheld>();
}

void WorldEnv::ApplySkyColors(RmSkyGround& sky) {
    const nn::util::Float4 sun = values.GetColor(Palette::SkySunColor, 0);
    sky.sunColor = {sun.x, sun.y, sun.z};
    sky.sunColorW = 1.0f;
    sky.sunColorScale = sun.w * exposureScale;
    for (s32 i = 0; i < 7; i++) sky.colorKeys[i].color = values.GetColor(Palette::SkyArbitraryColors + i, 0);

    sky.worldAltitude = pParamResource->pParam->Inherited<&WorldParam::altitudeOffset>();
    sky.viewDirYOffset = pParamResource->pParam->Inherited<&WorldParam::postfxViewDirYOffset>();
    sky.zenithAngleScale = pParamResource->pParam->Inherited<&WorldParam::postfxZenithAngleScale>();
    sky.colorKeys[6].sunMoonSwitch = sunMoonSwitch;
}

void WorldEnv::ApplySkyDistanceFog(RmSkyGround& sky, const EnvSkyFog* pFog) {
    sky.scatterFogNear = values.Get(Palette::ScatterFogNear, 0);
    sky.scatterFogFar = values.Get(Palette::ScatterFogFar, 0);
    sky.scatterFogDensity = NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::NoFog) ? 0.0f
        : nn::util::Max(values.Get(Palette::ScatterFogDensity, 0), 0.0f);
    sky.scatterFogAttenuation = nn::util::Max(values.Get(Palette::ScatterFogAttenuation, 0), 0.0f);
    sky.scatterFogHorizontal = nn::util::Max(values.Get(Palette::ScatterFogHorizontal, 0), 0.0f);
    if (pFog == nullptr) return;

    sky.adhocFogNear = overrideValues.HasFlag(Settings::IsFogNear) ? overrideValues.Get(Settings::FogNear, 0)
        : pFog->start;
    sky.adhocFogFar = overrideValues.HasFlag(Settings::IsFogFar) ? overrideValues.Get(Settings::FogFar, 0) : pFog->end;
    sky.adhocFogAttenuationGround = nn::util::Max(values.Get(Palette::FogAttenuationForGround, 0), 0.0f);
    sky.adhocFogAttenuationSky = nn::util::Max(values.Get(Palette::FogAttenuationForSky, 0), 0.5f);
    sky.adhocFogAttenuationSkyMinScale = 0.3f;
    sky.adhocFogColor = pFog->color;
}

void WorldEnv::ApplySky(const WorldEnvOverride& override) {
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr || pScene->pSkySource == nullptr) return;
    RmSkyGround& sky = *pScene->pSkySource;

    const nn::util::Float3 toSun =
        CalcDirection({sunDirection.x, nn::util::Max(sunDirection.y, nn::util::math::sin(state.frame.sunMotion.minSkyElevation)), sunDirection.z});
    const nn::util::Float3 direction = CalcDirection(toSun);
    sky.sunDirection = {-direction.x, -direction.y, -direction.z};
    ApplySkyColors(sky);
    ApplySkyDistanceFog(sky, pScene->pSkyFog);

    const auto pick = [](f32 set, f32 value) { return nn::util::math::isnan(set) ? value : set; };
    sky.amplifierRayleigh = nn::util::Max(values.Get(Palette::SkyRayleighAmplifier, 0), 0.0f);
    sky.symmetricalPropertyMie =
        nn::util::Clamp(pick(override.skyMieSymmetrical, values.Get(Palette::SkyMieSymmetrical, 0)), 0.0f, 1.0f);
    sky.amplifierMie = nn::util::Max(pick(override.skyMieAmplifier, values.Get(Palette::SkyMieAmplifier, 0)), 0.0f);

    const f32 value = values.Get(Palette::SkyCubeMapCoef, 0);
    if (*s_pRmRoot->ppMainScene != nullptr) pScene->cubeSkyScale = value * baseExposureScale / exposureScale;
    pScene->scatterFogOppositionScale = values.Get(Palette::ScatterFogOppositionScale, 0);
    if (pScene->pSunOcclusion != nullptr) {
        pScene->pSunOcclusion->altitude =
            pParamResource->pParam->Inherited<&WorldParam::postfxViewDirYOffset>();
    }
}

void WorldEnv::ApplyPost() {
    if (WorldGsys* pGsys = s_pWorldGsys) {
        for (s32 i = 0; i < 4; i++) pGsys->colors[i] = values.GetColor(Palette::EffectCloudColors + i, 0);
    }
    const RmModelScene* pMainScene = *s_pRmRoot->ppMainScene;
    if (pMainScene == nullptr || pMainScene->pPost1a48 == nullptr) return;
    EnvPost1a48& post = *pMainScene->pPost1a48;

    f32 unk48Offset = 0.0f;
    f32 unk88Scale = 1.0f;
    f32 unk560Offset = 0.0f;
    if (overrideValues.HasFlag(Settings::IsOverWriteBloom)) {
        unk48Offset = overrideValues.Get(Settings::BloomThresholdOffset, 0);
        unk88Scale = overrideValues.Get(Settings::BloomIntensityScale, 0);
        unk560Offset = overrideValues.Get(Settings::BloomClampedLuminanceOffset, 0);
    }
    post.clampedLuminance = nn::util::Max(values.Get(Palette::BloomClampedLuminance, 0) + unk560Offset, 0.0f);
    post.threshold = values.Get(Palette::BloomThreshold, 0) + unk48Offset;
    post.intensity = values.Get(Palette::BloomIntensity, 0) * unk88Scale;
    for (s32 i = 0; i < EnvPost1a48::LayerCount; i++) {
        const bool usesMainLight = values.GetFlag(Palette::BloomLayerUsesMainLightColor, i);
        post.layers[i].color = usesMainLight ? mainLight.color : values.GetColor(Palette::BloomLayerColor, i);
    }
    post.composePower = values.Get(Palette::BloomComposePower, 0);
    post.composeColor = values.GetColor(Palette::BloomComposeColor, 0);
}

void* SkyObjectRegistry::Find(s16 id) const {
    const s32* pEnd = ids + nn::util::Clamp(idCount, 0, static_cast<s32>(IdCountMax));
    const s32 found = std::find(ids, pEnd, id) != pEnd ? id : ids[0];
    const Entry& entry = pTable->pEntries[static_cast<u32>(found) < pTable->entryCount ? found : 0];
    return entry.isUsed ? pTable->ppObjects[entry.index] : nullptr;
}

void SkyObject::SetVisible(bool visible) {
    if (isVisible == visible) return;
    pModel->flags |= Model::Flag_Changed;
    isVisible = visible;
    pNode->flags |= Node::Flag_Changed;
}

s32 DayWindow::Wrap(s32 seconds) {
    const s32 rest = seconds % SecondsPerDay;
    return rest < 0 ? rest + SecondsPerDay : rest;
}

s32 DayWindow::GetSecondsBetween(s32 begin, s32 end) {
    const s32 seconds = end - begin;
    return seconds < 0 ? seconds + SecondsPerDay : seconds;
}

DayWindow DayWindow::Between(s32 begin, s32 end) {
    DayWindow window;
    window.begin = Wrap(begin);
    window.length = GetSecondsBetween(window.begin, Wrap(end));
    return window;
}

f32 DayWindow::GetProgress(s32 seconds) const {
    const u32 over = static_cast<u32>(GetSecondsBetween(Wrap(begin), Wrap(seconds)));
    return nn::util::Clamp(static_cast<f32>(over) / static_cast<f32>(length), 0.0f, 1.0f);
}

void WorldEnv::PlaceSkyObject(SkyObject& object, const NamedCamera& camera) const {
    const f32 altitude = pParamResource->pParam->Inherited<&WorldParam::postfxViewDirYOffset>();
    const nn::util::Float3 direction =
        CalcDirection({skyObjectTarget.x, skyObjectTarget.y - altitude, skyObjectTarget.z});
    const f32 distance = camera.pProjection->GetFar() * 0.9f;
    object.pTransform->position = {state.frame.skyObjectOrigin.x + direction.x * distance,
                                   state.frame.skyObjectOrigin.y + direction.y * distance,
                                   state.frame.skyObjectOrigin.z + direction.z * distance};
}

f32 WorldEnv::CalcSkyObjectIntensity(const RmScene* pScene) {
    f32 intensity = 1.0f;
    if (pScene != nullptr && pScene->pSkySource != nullptr) {
        intensity -= nn::util::Clamp(nn::util::Max(pScene->pSkySource->adhocFogAttenuationSky, 0.5f) * (1.0f / 3.0f),
                                     0.0f, 1.0f);
    }
    intensity *= (1.0f - values.Get(Palette::CloudyRatio, 0)) * (1.0f - values.Get(Palette::RainEffect, 0));

    const WmGlobalParam& param = WmParamSet::GetGlobalParam();
    const s32 end = sunTime.begin + sunTime.length + 60 * param.Inherited<&WmGlobalParam::skyObjectFadeEndMinutes>();
    const s32 begin = end - 60 * param.Inherited<&WmGlobalParam::skyObjectFadeMinutes>();
    const DayWindow fade = DayWindow::Between(begin, end);
    if (fade.Contains(state.timeOfDay)) intensity *= 1.0f - fade.GetProgress(state.timeOfDay);
    return intensity;
}

void WorldEnv::ApplySkyObject() {
    const RmModelScene* pMainScene = *s_pRmRoot->ppMainScene;
    if (pMainScene == nullptr || pMainScene->pSkyObjects == nullptr) return;
    void* pObject = pMainScene->pSkyObjects->Find(s_SkyObjectId);
    SkyObject* pSkyObject = pObject != nullptr ? CastToSkyObject(pObject) : nullptr;
    if (pSkyObject == nullptr) return;

    const bool isShown = NN_UTIL_HAS_ANY(flags, EnvWorldParamsFlag::ShowsSkyObject) &&
        !nn::util::math::isnan(state.frame.skyObjectOrigin.x);
    pSkyObject->SetVisible(isShown);
    if (!isShown) return;
    const NamedCamera* pCamera = FindNamedCamera(*s_pCameraManager, "Main");
    if (pCamera == nullptr) return;

    PlaceSkyObject(*pSkyObject, *pCamera);
    const RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    const f32 intensity = CalcSkyObjectIntensity(pScene);

    // the main light's color, else the sky's sun's
    nn::util::Float3 color{1.0f, 1.0f, 1.0f};
    f32 colorScale = 1.0f;
    if (pScene != nullptr) {
        if (const RmSkyGround* pSky = pScene->pSkySource) {
            color = {pSky->sunColor.x * pSky->sunColorScale, pSky->sunColor.y * pSky->sunColorScale, pSky->sunColor.z * pSky->sunColorScale};
            colorScale = pSky->sunColorW;
        }
        if (pScene->lights.pMain != nullptr) color = pScene->lights.pMain->color;
    }
    const f32 scale = colorScale * intensity;
    pSkyObject->color = {color.x * scale, color.y * scale, color.z * scale};
    pSkyObject->colorScale = colorScale;
}

void WorldEnv::ApplyShadowFade(const RmRoot& root) {
    const f32 value = shadowFade > 0.0f ? (1.0f - shadowFade) * cloudShadowRate : cloudShadowRate;
    if (!UpdateApplied(appliedCloudShadowRate, value)) return;
    if (const RmModelScene* pMainScene = *root.ppMainScene) {
        pMainScene->pObj19c0->densityScale = value;
        pMainScene->pObj19c0->unk5c8 = value;
    }
}

void WorldEnv::ApplyDepthShadow(RmScene& scene, const WorldEnvOverride& override) {
    f32 off = values.Get(Palette::DepthShadowStrength, 0);
    f32 scale = depthShadowScale;
    f32 value = softShadowRate;
    if (shadowFade > 0.0f) {
        const WmGlobalParam* pParam = &WmParamSet::GetGlobalParam();
        const f32 limit = pParam->Inherited<&WmGlobalParam::lightningShadowCurve>()
                              .range;
        const f32 least = pParam->Inherited<&WmGlobalParam::lightningFlashImTransRemainTime>();
        if (!(limit - lightningTime >= least) || !(lightningTime > 0.0f)) {
            scale -= shadowFade * scale;
            value = 0.0f;
        }
    }

    if (NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::NoDepthShadow)) {
        off = 0.0f;
        scale = 0.0f;
    } else if (NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::FullDepthShadow)) {
        off = 1.0f;
        scale = 1.0f;
    } else {
        const bool hasScale = !nn::util::math::isnan(override.depthShadowScale);
        const bool hasOff = !nn::util::math::isnan(override.depthShadowOff);
        if (hasScale) scale = override.depthShadowScale;
        if (hasOff) off = override.depthShadowOff;
        if (hasScale || hasOff) value = 0.0f;
    }
    const bool isNewOff = UpdateApplied(appliedDepthShadowOff, off);
    const bool isNewScale = UpdateApplied(appliedDepthShadowScale, scale);
    if ((isNewOff || isNewScale) && !NN_UTIL_HAS_ANY(scene.flags1178, RmSceneFlag1178::OwnDepthShadow)) {
        SetDepthShadowWords(scene, off, scale);
    }
    UpdateApplied(appliedSoftShadowRate, value);
}

void WorldEnv::ApplyLocalShadowOverrides(LocalShadowManager& shadow) const {
    shadow.overrideQuality = GetEnvInt(overrideValues, Settings::LocalDepthShadowQuality);
    shadow.overrideBlurWidth = overrideValues.Get(Settings::LocalDepthShadowBlurWidth, 0);
    shadow.overrideDensity = overrideValues.Get(Settings::LocalDepthShadowDensity, 0);

    shadow.overridesDirection = overrideValues.HasFlag(Settings::IsLocalDepthShadowDir);
    shadow.overrideDirection = {-0.0f, -1.0f, -0.0f};
    if (shadow.overridesDirection)
        shadow.overrideDirection = CalcDirection(overrideValues.GetVector(Settings::LocalDepthShadowDir));

    shadow.overridesPolygonOffset = overrideValues.HasFlag(Settings::IsOverLDShadowPolygonOffset);
    shadow.overridePolygonOffset = {0.0f, 0.0f};
    if (shadow.overridesPolygonOffset)
        shadow.overridePolygonOffset = {overrideValues.Get(Settings::LDShadowPolyOffsetScale, 0),
                           overrideValues.Get(Settings::LDShadowPolyOffsetOffset, 0)};

    shadow.overridesAo = overrideValues.HasFlag(Settings::IsOverwriteLocalDepthShadowAO);
    shadow.downwardLight = 0;
    shadow.overrideAoModeRate =
        shadow.overridesAo ? overrideValues.Get(Settings::LocalDepthShadowAoModeRate, 0) : 0.0f;

    shadow.overridesFadeDistance = overrideValues.HasFlag(Settings::IsOverLDShadowFadeDist);
    shadow.overrideFadeStart =
        shadow.overridesFadeDistance ? overrideValues.Get(Settings::LDShadowFadeStartDist, 0) : 50.0f;
    shadow.overrideFadeEnd =
        shadow.overridesFadeDistance ? overrideValues.Get(Settings::LDShadowFadeEndDist, 0) : 80.0f;
}

void WorldEnv::ApplyLocalShadow(RmScene& scene, LocalShadowManager& shadow) {
    shadow.flags = values.GetFlag(Palette::LocalDepthShadowOverwrite, 0)
                       ? shadow.flags | LocalManagerFlag::kOverwriteBlurWidth
                       : shadow.flags & ~LocalManagerFlag::kOverwriteBlurWidth;
    shadow.paletteBlurWidth = values.Get(Palette::LocalDepthShadowBlurWidth, 0);
    shadow.dungeonAoRatio = values.Get(Palette::LocalDepthShadowDgnAoRatio, 0);
    shadow.playerAoScale = values.Get(Palette::LocalDepthShadowPlayerAoScale, 0);

    const bool isOverridden = overrideValues.HasFlag(Settings::IsLocalDepthShadow);
    if (isOverridden) ApplyLocalShadowOverrides(shadow);
    shadow.overridesOn = isOverridden;
    scene.localShadowAoRatioToSubChara = isOverridden
        ? overrideValues.Get(Settings::LDShadowAOAffectRatioToSubChara, 0) : 0.0f;
}

void WorldEnv::ApplyLeavesProjector(RmScene& scene) {
    EnvProjector* pObject = scene.pLeavesProjector;
    const bool isOverridden = pObject != nullptr && overrideValues.HasFlag(Settings::IsDemoLeavesShadowOverWrite);
    const bool isReplaced = isOverridden || (pObject != nullptr && values.GetFlag(Palette::LeavesShadowOverwrite, 0));
    if (!isReplaced) {
        if (NN_UTIL_HAS_ANY(flags, EnvWorldParamsFlag::LeavesProjectorReplaced)) {
            pObject->viewPos = savedLeavesViewPos;
            pObject->viewAt = savedLeavesViewAt;
        }
        flags = flags & ~EnvWorldParamsFlag::LeavesProjectorReplaced;
        return;
    }
    if (!NN_UTIL_HAS_ANY(flags, EnvWorldParamsFlag::LeavesProjectorReplaced)) {
        savedLeavesViewPos = pObject->viewPos;
        savedLeavesViewAt = pObject->viewAt;
    }
    flags = flags | EnvWorldParamsFlag::LeavesProjectorReplaced;
    pObject->viewPos = isOverridden ? overrideValues.GetVector(Settings::DemoLeavesShadowViewPos)
                                    : values.GetVector(Palette::LeavesShadowViewPos, 0);
    pObject->viewAt = isOverridden ? overrideValues.GetVector(Settings::DemoLeavesShadowViewAt)
                                    : values.GetVector(Palette::LeavesShadowViewAt, 0);
}

void WorldEnv::ApplyShadows(const WorldEnvOverride& override) {
    if (const RmModelScene* pMainScene = *s_pRmRoot->ppMainScene) {
        if (auto* pObject = reinterpret_cast<World19c0*>(pMainScene->pObj19c0)) {
            pObject->animTransVel = {0.0f, 0.0f};
            pObject->biasTrans = clouds.translation;
        }
    }
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr) return;
    ApplyShadowFade(*s_pRmRoot);
    ApplyDepthShadow(*pScene, override);
    if (pScene->pLocalShadow != nullptr) {
        ApplyLocalShadow(*pScene, *pScene->pLocalShadow);
    }
    const f32 value = HasOverrides() ? overrideValues.Get(Settings::NoseShadowDeformRatio, 0) : 0.0f;
    if (!NN_UTIL_HAS_ANY(pScene->envFlags, EnvFlag::KeepsNoseShadowDeformRatio)) pScene->noseShadowDeformRatio = value;
    ApplyLeavesProjector(*pScene);

    pScene->staticDepthShadowGaussianNum =
        pParamResource->pParam->Inherited<&WorldParam::staticDepthShadowGaussianNum>();
    pScene->staticDepthShadowClampMin =
        pParamResource->pParam->Inherited<&WorldParam::staticDepthShadowClampMin>();
    pScene->staticDepthShadowClampMax =
        pParamResource->pParam->Inherited<&WorldParam::staticDepthShadowClampMax>();
}

void WorldEnv::ApplyViews(const WorldEnvOverride& override) {
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr) return;
    if (const RmModelScene* pMainScene = *s_pRmRoot->ppMainScene) {
        const s32 viewCount = pMainScene->GetViewCount();
        for (s32 i = 0; i < viewCount; i++) {
            pScene->pItems[static_cast<u32>(i) < pScene->itemCount ? i : 0].dayParts = dayParts;
        }
    }
    const f32 value = nn::util::math::isnan(override.sceneDb4) ? 1.0f : override.sceneDb4;
    if (UpdateApplied(appliedDb4, value) && s_pEnvPlayer->renderingMode == RenderingMode::MainField) pScene->unkDb4 = value;
}

f32 WorldEnv::CalcStarBrightness() const {
    if (state.skyMode != 1 && state.skyMode != 3) return 0.0f;
    const auto toSeconds = [](f32 hours) { return static_cast<s32>(hours * 3600.0f); };
    const WmGlobalParam& global = WmParamSet::GetGlobalParam();
    const s32 comeOut = toSeconds(global.Inherited<&WmGlobalParam::starFadeInBegin>());
    const s32 areOut = comeOut + toSeconds(global.Inherited<&WmGlobalParam::starFadeInHours>());
    const s32 fade = toSeconds(global.Inherited<&WmGlobalParam::starFadeOutBegin>());
    const s32 areGone = fade + toSeconds(global.Inherited<&WmGlobalParam::starFadeOutHours>());

    if (DayWindow::Between(areOut, fade).Contains(state.timeOfDay)) return 1.0f;
    const DayWindow fadeOut = DayWindow::Between(fade, areGone);
    if (fadeOut.Contains(state.timeOfDay)) return 1.0f - fadeOut.GetProgress(state.timeOfDay);
    if (DayWindow::Between(areGone, comeOut).Contains(state.timeOfDay)) return 0.0f;
    return DayWindow::Between(comeOut, areOut).GetProgress(state.timeOfDay);
}

void WorldEnv::ApplyStars() {
    const RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr || pScene->pStars == nullptr) return;
    EnvStars& stars = *pScene->pStars;

    // (the clouds hide them)
    const f32 clear = nn::util::Clamp(1.0f - values.Get(Palette::CloudyRatio, 0), 0.0f, 1.0f);
    const f32 brightness = clear * CalcStarBrightness();
    stars.isOn = brightness > 0.0f;
    if (!stars.isOn) return;
    if (stars.brightness != stars.appliedBrightness) stars.ownBrightness = stars.brightness;
    stars.brightness = stars.ownBrightness * brightness;
    stars.appliedBrightness = stars.brightness;
}

void WorldEnv::SetDofOverrides(DofSettings& dof) const {
    constexpr u32 Slot = 3;
    DofVignetting settings;
    settings.color = overrideValues.GetColor(Settings::VignettingColor);
    settings.shapeParam58 = GetEnvVector2(overrideValues, Settings::VignettingShapeScale);
    settings.shapeParam78 = GetEnvVector2(overrideValues, Settings::VignettingShapeOffset);
    settings.shapeParam38.x = overrideValues.Get(Settings::VignettingRange, 0);
    settings.shapeParam38.y = overrideValues.Get(Settings::VignettingGradationRange, 0);
    settings.blur = overrideValues.Get(Settings::VignettingBlur, 0);
    settings.shapeType = GetEnvInt(overrideValues, Settings::VignettingShapeType);
    settings.blend = GetEnvInt(overrideValues, Settings::VignettingBlendType);
    settings.isOn = 1;
    settings.useColor = overrideValues.HasFlag(Settings::IsEnableVignettingColor);
    settings.useBlur = overrideValues.HasFlag(Settings::IsEnableVignettingBlur);
    dof.SetSettings(settings, Slot, -1);
}

void WorldEnv::ApplyDofSettings() {
    const RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr || pScene->pDofSettings == nullptr) return;
    DofSettings& dof = *pScene->pDofSettings;
    const auto getIndex = [](u32 slot) { return slot < DofSettings::SlotCount ? slot : 0; };
    const auto mark = [](u32& mask, u32 slot) { nn::os::AtomicRef<u32>(mask).fetch_or(1u << (slot & 31)); };

    for (s32 i = 0; i < dof.viewCount; i++) {
        DofSettings::View& view = dof.pViews[i];
        DofFocus& focus = view.focuses[getIndex(dofSlot)];
        focus.lens = dofFocus;
        focus.type = DofFocus::Type_Lens;
        mark(view.focusMask, dofSlot);
    }
    if (static_cast<s32>(dofSlot) > 1) {
        WorldGsys& gsys = *s_pWorldGsys;
        WorldGsys::CloudWind& wind = gsys.cloudWinds[gsys.frameIndex < 2 ? gsys.frameIndex : 0];
        wind.isSet = 1;
        wind.x = dofFocus.fNumber;
        wind.y = dofFocus.distance;
    }

    if (HasOverrides() && overrideValues.HasFlag(Settings::IsEnableOverwriteVignetting)) {
        SetDofOverrides(dof);
    } else if (hasDofVignetting == 1 && dofVignetting.isOn == 1) {
        const u32 slot = nn::util::Max(dofSlot, 2u);
        for (s32 i = 0; i < dof.viewCount; i++) {
            dof.pViews[i].settings[getIndex(slot)] = dofVignetting;
            mark(dof.pViews[i].settingsMask, slot);
        }
    }
    for (s32 i = 0; i < dof.viewCount; i++) {
        dof.pViews[i].indirects[getIndex(dofSlot)] = dofIndirect;
        mark(dof.pViews[i].indirectMask, dofSlot);
    }
}

void WorldEnv::ApplyViewWords(RmScene& scene, const RmModelScene& mainScene) const {
    const auto getItem = [&scene](s32 i) -> RmItem& {
        return scene.pItems[static_cast<u32>(i) < scene.itemCount ? i : 0];
    };
    const f32 dayFraction = static_cast<f32>(state.timeOfDay) * (1.0f / DayWindow::SecondsPerDay);
    const s32 timeViewCount = mainScene.GetViewCount();
    for (s32 i = 0; i < timeViewCount; i++) getItem(i).dayFraction = dayFraction;

    const s32 viewCount = mainScene.GetViewCount();
    for (s32 i = 0; i < viewCount; i++) {
        RmItem& item = getItem(i);
        item.unk5a0[0] = {weather.unk00[0], weather.unk00[4], weather.unk00[5], weather.unk00[1]};
        item.unk5a0[1] = {weather.unk00[2], weather.unk00[6], weather.unk00[7], weather.unk00[3]};
        std::copy(std::begin(weather.unk28), std::end(weather.unk28), item.unk530);
    }
}

void WorldEnv::ApplyRain(RmScene& scene) {
    const f32 rainExposure = values.Get(Palette::RainExposureRate, 0);
    const f32 doubled = values.Get(Palette::RainRatio, 0) * 2.0f;
    const f32 weight = doubled > 1.0f ? 1.0f : doubled;
    const bool isNewExposure = UpdateApplied(appliedRainExposure, rainExposure);
    const bool isNewUnused = UpdateApplied(appliedRainUnused, 0.0f);
    const bool isNewWeight = UpdateApplied(appliedBlendWeight, weight);
    if (isNewExposure || isNewUnused || isNewWeight) {
        scene.rainExposureRate = rainExposure;
        scene.blendWeight = weight;
    }
    scene.humidityWetRatio = values.Get(Palette::HumidityWetRatio, 0);
}

void WorldEnv::ApplyModelPart(WorldManager& manager) const {
    if (weather.movesModelPart != 1) return;
    WorldActorRef actor = AcquireWorldActor(manager.pActorLink);
    if (actor.pActor != nullptr) {
        ModelPartHandle parts[2];
        if (void* pModel = GetActorModel(actor.pActor)) FindModelParts(pModel, &modelPartKey, parts, 2);
        SetModelPartTransform(parts, modelPartTransform);
    }
    ReleaseWorldActor(actor);
}

void WorldEnv::ApplyCloudRatio(RmScene& scene) {
    const f32 ratio = values.Get(Palette::CloudyRatio, 0);
    if (!UpdateApplied(appliedCloudRatio, ratio)) return;
    RmParamSet& params = *scene.pParams978;
    scene.paramMutex.Lock();
    const s32 index = params.FindParam(scene.paramContext, "p_dynamic_cloud_ratio");
    if (index != -1) params.SetParam(scene.paramContext, index, nn::util::Clamp(1.0f - ratio, 0.0f, 1.0f));
    scene.paramMutex.Unlock();
}

void WorldEnv::ApplyOverrideWords(RmScene& scene) const {
    scene.enableParaFilter = overrideValues.HasFlag(Settings::IsEnableParaFilter);
    if (scene.enableParaFilter) {
        scene.paraFilterFadeStartPos = GetEnvVector2(overrideValues, Settings::ParaFilterFadeStartPos);
        scene.paraFilterFadeEndPos = GetEnvVector2(overrideValues, Settings::ParaFilterFadeEndPos);
        scene.paraFilterColor = overrideValues.GetColor(Settings::ParaFilterColor);
    } else {
        scene.paraFilterFadeStartPos = {0.0f, 0.0f};
        scene.paraFilterFadeEndPos = {1.0f, 1.0f};
        scene.paraFilterColor = {1.0f, 1.0f, 1.0f, 1.0f};
    }
    scene.enableSsaoMacroMode = overrideValues.HasFlag(Settings::IsEnableSsaoMacroMode);
}

void WorldEnv::ApplyWeather() {
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr) return;
    if (state.isReset == 1 && pScene->pCubeProbe != nullptr) {
        pScene->pCubeProbe->flags |= agl::env::CubeCopyFlag::kRestart;
        pScene->pCubeProbe->burstFrames = -1;
    }
    if (const RmModelScene* pMainScene = *s_pRmRoot->ppMainScene) ApplyViewWords(*pScene, *pMainScene);

    const f32 sum = shadowFade + mainLight.darkness;
    const f32 value = sum > 1.0f ? 1.0f : sum;
    if (UpdateApplied(appliedLightDarkness, value)) pScene->lightDarkness = value;
    ApplyRain(*pScene);
    ApplyModelPart(*s_pWorldManager);
    ApplyCloudRatio(*pScene);
    if (EnvWhiteBalance* pWhiteBalance = pScene->pWhiteBalance) {
        pWhiteBalance->temperature = values.Get(Palette::WhiteBalanceTemperature, 0);
        pWhiteBalance->tint = values.Get(Palette::WhiteBalanceTint, 0);
    }
    pScene->causticsIntensity = values.Get(Palette::CausticsIntensity, 0);
    pScene->causticsReflectionIntensity = values.Get(Palette::CausticsReflectionIntensity, 0);
    pScene->causticsShadowAffectedRatio = values.Get(Palette::CausticsShadowAffectedRatio, 0);
    pScene->ssrIntensityScale = values.Get(Palette::SsrIntensityScale, 0);
    pScene->timeHours = static_cast<f32>(state.timeOfDay) * (1.0f / 3600.0f);
    ApplyOverrideWords(*pScene);
}

void WorldEnv::Apply(const WorldEnvOverride& override) {
    nn::os::LockMutex(&mutex);
    if (NN_UTIL_HAS_ANY(flags, EnvWorldParamsFlag::Active)) {
        ApplyExposure();
        ApplyLights();
        ApplySkyFog();
        ApplyVolumeFog();
        ApplySky(override);
        ApplyPost();
        ApplySkyObject();
        ApplyShadows(override);
        ApplyViews(override);
        ApplyStars();
        ApplyDofSettings();
        ApplyWeather();
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
