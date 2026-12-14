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

const agl::utl::ParameterTypeId VolumeFogNoiseParamTypeId{};
const agl::utl::ParameterTypeId WorldParamTypeId{};

namespace {

constexpr f32 DefaultKelvin = 6500.0f;

/// The scene when the world may write to it
RmScene* GetActiveScene(const EnvPlayer& player) {
    RmScene* pScene = player.pScene;
    if (pScene == nullptr || (pScene->renderFlags & RmScene::RenderFlag_ApplyRenderingMode) == 0) return nullptr;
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
    return isSet(values448.next) || isSet(values448.previous);
}

void WorldEnv::ApplyExposure() {
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr) return;
    SetSceneExposure(*pScene, adjustedExposure, exposureScale, baseExposureScale, false);

    WorldCa8& object = *static_cast<WorldCa8*>(pScene->pCa8);
    const f32 value = values.Get(0x7c, 0);
    object.unk248 = values.Get(0x7d, 0);
    object.unk208 = value;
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
        isOff = !HasOverrides() || (values448.HasFlag(0x24) && values448.HasFlag(0x25));
        break;
    }
    if (*root.ppMainScene != nullptr) scene.unkD94 = isOff ? 0.0f : 1.0f;

    if (!HasOverrides()) {
        scene.unkD78 = 0.0f;
        scene.unkD7c = 1.0f;
        scene.unk1544 = 0;
        return;
    }
    scene.unkD78 = values448.HasFlag(0x2c) ? 1.0f : 0.0f;
    scene.unkD7c = values448.HasFlag(0x33) ? 1.0f : 0.0f;
    scene.unk1544 = values448.HasFlag(0x26);
    if (scene.unk1544) scene.unk1540 = values448.Get(0x2b, 0);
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
    if (HasOverrides() && values448.HasFlag(0x3b)) {
        SetSceneLightTemperature(scene, values448.Get(0x3c, 0), values448.Get(0x3d, 0), values448.Get(0x3e, 0));
    } else {
        SetSceneLightTemperature(scene, DefaultKelvin, 0.0f, 1.0f);
    }
}

void WorldEnv::ApplyAmbient(RmScene& scene) {
    const f32 exposureRatio = exposureScale / baseExposureScale;
    const f32 diffuse = (flagsCf8 & Flag_OwnDiffuseAmbient ? ownDiffuseAmbient : values.Get(0x51, 0)) * exposureRatio;
    if (UpdateApplied(appliedDiffuseAmbient, diffuse)) SetDiffuseAmbientIntensity(scene, diffuse);
    const f32 specular = values.Get(0xb, 0) * exposureRatio;
    if (UpdateApplied(appliedSpecularAmbient, specular)) SetSpecularAmbientIntensity(scene, specular);

    const nn::util::Float4 tint = values.GetColor(0x52, 0);
    scene.pShadingAnalyzer->tintColor = {tint.x * tint.w, tint.y * tint.w, tint.z * tint.w, 1.0f};
}

void WorldEnv::ApplyHemisphere(RmScene& scene) {
    scene.unkDdc = values.Get(0xc, 0);
    scene.unkDe0 = values.Get(0xd, 0);
    scene.unkDe4 = values.Get(0xe, 0);

    const nn::util::Float4 colors[2] = {values.GetColor(0x72, 0), values.GetColor(0x73, 0)};
    f32 scale = values.Get(0x74, 0);
    if (values.GetFlag(0x75, 0)) scale *= exposureScale;
    for (s32 i = 0; i < 2; i++) {
        scene.hemisphereColors[i] = {colors[i].x * scale, colors[i].y * scale, colors[i].z * scale, colors[i].w * scale};
    }
}

void WorldEnv::ApplyBlendedLight(RmScene& scene, EnvLight& light) {
    f32 intensity = values.Get(0xa, 0);
    nn::util::Float4 color{1.0f, 1.0f, 1.0f, 1.0f};
    nn::util::Float3 direction{0.0f, 0.0f, 1.0f};
    bool hasDirection = false;
    if (HasOverrides()) {
        if (values448.HasFlag(0x35)) intensity = values448.Get(0x36, 0);
        if (values448.HasFlag(0x39)) color = values448.GetColor(0x3a);
        hasDirection = values448.HasFlag(0x37);
        if (hasDirection) direction = values448.GetVector(0x38);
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

    *s_pRainRate = values448.HasFlag(0x5d) ? values448.Get(0x5e, 0) : 1.0f;
    if (auto* pLight = const_cast<EnvLight*>(pScene->lights.pBlended)) ApplyBlendedLight(*pScene, *pLight);
}

void WorldEnv::ApplySkyFog() {
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr || pScene->pSkyFog == nullptr) return;
    EnvSkyFog& fog = *pScene->pSkyFog;
    // (the limits are blended to as the fog's color is)
    const auto limit = [this](f32 value, f32 limited) {
        if (skyFogLimit <= 0.0f) return value;
        if (skyFogLimit >= 1.0f) return limited;
        return BlendEnvValues(GetEnvBlendType(0x4c), value, limited, skyFogLimit);
    };

    nn::util::Float4 color = values.GetColor(0x4c, 0);
    if (skyFogOverride > 0.0f) {
        const f32 t = nn::util::Min(skyFogOverride, 1.0f);
        color = {Lerp(color.x, 0.499f, t), Lerp(color.y, 0.935f, t), Lerp(color.z, 0.792f, t), Lerp(color.w, 0.3f, t)};
    }
    f32 density = limit(color.w, nn::util::Min(color.w, skyFogMaxDensity));
    if (values448.HasFlag(6)) density = values448.Get(7, 0);
    if (flagsCf8 & Flag_NoFog) density = 0.0f;
    fog.color = {color.x, color.y, color.z, density};

    f32 start = values.Get(0x4d, 0);
    if (skyFogOverride > 0.0f) start = Lerp(start, -25.0f, skyFogOverride);
    fog.start = limit(start, nn::util::Max(start, skyFogMinStart));

    f32 end = values.Get(0x4e, 0);
    if (skyFogOverride > 0.0f) end = Lerp(end, 600.0f, skyFogOverride);
    fog.end = limit(end, nn::util::Max(end, skyFogMinEnd));

    pScene->unkDbc = nn::util::math::fmax(values.Get(0x53, 0), 0.001f);
}

void WorldEnv::SetVolumeFogNoise(VolumeFogRecord& record) const {
    record.usesNoise[0] = GetParam(&WorldParam::volumeFogEnableNoise, &WorldParam::ownVolumeFogEnableNoise);
    if (record.usesNoise[0] != 1) return;

    using Param = VolumeFogNoiseParam;
    const Param* pParam = GetParam(&WorldParam::pVolumeFogNoise, &WorldParam::ownVolumeFogNoise);
    const auto get = [pParam](auto pValue, u8 Param::*pOwn) {
        return agl::utl::GetInheritedValue(pParam, pValue, pOwn, VolumeFogNoiseParamTypeId);
    };
    record.noises[0] = {get(&Param::noise1Scale, &Param::ownNoise1Scale),
                        get(&Param::noise1Velocity, &Param::ownNoise1Velocity),
                        get(&Param::noise1Strength, &Param::ownNoise1Strength),
                        get(&Param::noise1Cutoff, &Param::ownNoise1Cutoff)};
    record.noises[1] = {get(&Param::noise2Scale, &Param::ownNoise2Scale),
                        get(&Param::noise2Velocity, &Param::ownNoise2Velocity),
                        get(&Param::noise2Strength, &Param::ownNoise2Strength),
                        get(&Param::noise2Cutoff, &Param::ownNoise2Cutoff)};
    record.windScale = get(&Param::windScale, &Param::ownWindScale);
}

void WorldEnv::SetVolumeFogSets(VolumeFogRecord& record) {
    constexpr s32 EnableFog[] = {0x18, 0x19};
    for (s32 i = 0; i < VolumeFogRecord::SetCount; i++) {
        record.sets[i].unk00[0] = values.GetFlag(EnableFog[i], 0);
        if (record.sets[i].unk00[0]) FillVolumeFogSet(&record.sets[i], *this, i);
    }

    // (the override settings' values, from the first one's index on)
    const auto setDistances = [this](EnvFogRecord& set, s32 first) {
        set.nearDensity = values448.Get(first, 0);
        set.nearFadeStart = values448.Get(first + 1, 0);
        set.nearFadeEnd = values448.Get(first + 2, 0);
        set.farDensity = values448.Get(first + 3, 0);
        set.farFadeStart = values448.Get(first + 4, 0);
        set.farFadeEnd = values448.Get(first + 5, 0);
    };
    if (values448.HasFlag(0xd)) {
        record.sets[0].unk70 = values448.Get(0x13, 0);
        record.sets[1].unk70 = values448.Get(0x1b, 0);
    }
    if (values448.HasFlag(0x14)) setDistances(record.sets[0], 0x15);
    if (values448.HasFlag(0x1c)) setDistances(record.sets[1], 0x1d);
}

void WorldEnv::ApplyVolumeFog() {
    const RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr) return;
    EnvVolumeFog& fog = *pScene->pVolumeFog;

    const bool isOn = values.GetFlag(0x10, 0) && (flagsCf8 & Flag_NoVolumeFog) == 0;
    if (isOn) {
        fog.flags &= ~EnvVolumeFog::Flag_Off;
        fog.clearSkyFogCopy10 = values.GetFlag(0x11, 0);
        fog.startDistance = GetParam(&WorldParam::volumeFogStartDistance, &WorldParam::ownVolumeFogStartDistance);
        fog.endDistance = GetParam(&WorldParam::volumeFogEndDistance, &WorldParam::ownVolumeFogEndDistance);
        fog.usesFixedZPower =
            GetParam(&WorldParam::volumeFogEnableConstantZPow, &WorldParam::ownVolumeFogEnableConstantZPow);
        fog.fixedZPower = GetParam(&WorldParam::volumeFogConstantZPow, &WorldParam::ownVolumeFogConstantZPow);

        // the lights' scales: the main light, the probes' baked, sky and bounced light, the dynamic lights
        const bool isOverridden = values448.HasFlag(0xd);
        const auto getScale = [&](s32 index, s32 overrideIndex) {
            return isOverridden ? values448.Get(overrideIndex, 0) : values.Get(index, 0);
        };
        fog.unk1288 = getScale(0x12, 0xe);
        fog.unk128c = {getScale(0x13, 0xf), getScale(0x14, 0x10), getScale(0x15, 0x11), getScale(0x16, 0x12)};
        fog.unk1270 = values.Get(0x17, 0);

        fog.sceneRecord.SetDefaults();
        SetVolumeFogNoise(fog.sceneRecord);
        SetVolumeFogSets(fog.sceneRecord);
    } else {
        fog.flags |= EnvVolumeFog::Flag_Off;
        fog.clearSkyFogCopy10 = 0;
        fog.startDistance = 1.0f;
        fog.endDistance = 200.0f;
        fog.usesFixedZPower = 0;
        fog.fixedZPower = 1.0f;
        fog.unk1288 = 1.0f;
        fog.unk128c = {1.0f, 1.0f, 1.0f, 1.0f};
        fog.unk1270 = 1.0f;
    }
    fog.clearUnk49c = isOn;
    fog.unk1276 = isOn;
    fog.usesOwnLightColor = 0;
    fog.nearRatioThreshold = 0.4f;
    fog.nearDistance = 15.0f;
    fog.ownLightColor = {1.0f, 1.0f, 1.0f};
    fog.unk1284 = 1.0f;
    fog.resScaleMode1 = GetParam(&WorldParam::volumeFogResScaleConsole, &WorldParam::ownVolumeFogResScaleConsole);
    fog.resScaleDefault = GetParam(&WorldParam::volumeFogResScaleHandheld, &WorldParam::ownVolumeFogResScaleHandheld);
}

void WorldEnv::ApplySkyColors(RmSkyGround& sky) {
    const nn::util::Float4 sun = values.GetColor(0x3b, 0);
    sky.sunColor = {sun.x, sun.y, sun.z};
    sky.unk6fc = 1.0f;
    sky.sunColorScale = sun.w * exposureScale;
    for (s32 i = 0; i < 7; i++) sky.colorKeys[i].color = values.GetColor(0x6b + i, 0);

    sky.worldAltitude = GetParam(&WorldParam::altitudeOffset, &WorldParam::ownAltitudeOffset);
    sky.viewDirYOffset = GetParam(&WorldParam::postfxViewDirYOffset, &WorldParam::ownPostfxViewDirYOffset);
    sky.zenithAngleScale = GetParam(&WorldParam::postfxZenithAngleScale, &WorldParam::ownPostfxZenithAngleScale);
    sky.colorKeys[6].unk10 = skyB5c;
}

void WorldEnv::ApplySkyDistanceFog(RmSkyGround& sky, const EnvSkyFog* pFog) {
    sky.fogStart = values.Get(0x43, 0);
    sky.fogEnd = values.Get(0x44, 0);
    sky.unk8c0 = flagsCf8 & Flag_NoFog ? 0.0f : nn::util::Max(values.Get(0x45, 0), 0.0f);
    sky.unk8e0 = nn::util::Max(values.Get(0x46, 0), 0.0f);
    sky.unk900 = nn::util::Max(values.Get(0x47, 0), 0.0f);
    if (pFog == nullptr) return;

    sky.unk920 = values448.HasFlag(8) ? values448.Get(9, 0) : pFog->start;
    sky.unk940 = values448.HasFlag(0xa) ? values448.Get(0xb, 0) : pFog->end;
    sky.unk960 = nn::util::Max(values.Get(0x4f, 0), 0.0f);
    sky.unk980 = nn::util::Max(values.Get(0x50, 0), 0.5f);
    sky.unk9a0 = 0.3f;
    sky.unk9c0 = pFog->color;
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
    sky.amplifierRayleigh = nn::util::Max(values.Get(0x3c, 0), 0.0f);
    sky.symmetricalPropertyMie = nn::util::Clamp(pick(override.sky698, values.Get(0x3d, 0)), 0.0f, 1.0f);
    sky.amplifierMie = nn::util::Max(pick(override.sky6b8, values.Get(0x3e, 0)), 0.0f);

    const f32 value = values.Get(0xf, 0);
    if (*s_pRmRoot->ppMainScene != nullptr) pScene->unkE74 = value * baseExposureScale / exposureScale;
    pScene->unkDe8 = values.Get(0x81, 0);
    if (pScene->pSunOcclusion != nullptr) {
        pScene->pSunOcclusion->altitude =
            GetParam(&WorldParam::postfxViewDirYOffset, &WorldParam::ownPostfxViewDirYOffset);
    }
}

void WorldEnv::ApplyPost() {
    if (WorldGsys* pGsys = s_pWorldGsys) {
        for (s32 i = 0; i < 4; i++) pGsys->colors[i] = values.GetColor(0x76 + i, 0);
    }
    const RmModelScene* pMainScene = *s_pRmRoot->ppMainScene;
    if (pMainScene == nullptr || pMainScene->pPost1a48 == nullptr) return;
    EnvPost1a48& post = *pMainScene->pPost1a48;

    f32 unk48Offset = 0.0f;
    f32 unk88Scale = 1.0f;
    f32 unk560Offset = 0.0f;
    if (values448.HasFlag(0x5f)) {
        unk48Offset = values448.Get(0x60, 0);
        unk88Scale = values448.Get(0x61, 0);
        unk560Offset = values448.Get(0x62, 0);
    }
    post.unk560 = nn::util::Max(values.Get(0x30, 0) + unk560Offset, 0.0f);
    post.unk48 = values.Get(0x31, 0) + unk48Offset;
    post.unk88 = values.Get(0x32, 0) * unk88Scale;
    for (s32 i = 0; i < EnvPost1a48::LayerCount; i++) {
        const bool usesMainLight = values.GetFlag(0x34, i);
        post.layers[i].color = usesMainLight ? mainLight.color : values.GetColor(0x35, i);
    }
    post.unk5a0 = values.Get(0x33, 0);
    post.unkA8 = values.GetColor(0x36, 0);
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
    const f32 altitude = GetParam(&WorldParam::postfxViewDirYOffset, &WorldParam::ownPostfxViewDirYOffset);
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
        intensity -= nn::util::Clamp(nn::util::Max(pScene->pSkySource->unk980, 0.5f) * (1.0f / 3.0f), 0.0f, 1.0f);
    }
    intensity *= (1.0f - values.Get(0x60, 0)) * (1.0f - values.Get(0x61, 0));

    const WmGlobalParam& param = WmParamSet::GetGlobalParam();
    const auto getSeconds = [&param](s32 WmGlobalParam::*pValue, u8 WmGlobalParam::*pOwn) {
        return 60 * agl::utl::GetInheritedValue(&param, pValue, pOwn, WmGlobalParamTypeId);
    };
    const s32 end = sunTime.begin + sunTime.length +
                    getSeconds(&WmGlobalParam::skyObjectFadeEndMinutes, &WmGlobalParam::ownSkyObjectFadeEndMinutes);
    const s32 begin =
        end - getSeconds(&WmGlobalParam::skyObjectFadeMinutes, &WmGlobalParam::ownSkyObjectFadeMinutes);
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

    const bool isShown = (flags & Flag_ShowsSkyObject) && !nn::util::math::isnan(state.frame.skyObjectOrigin.x);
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
            colorScale = pSky->unk6fc;
        }
        if (pScene->lights.pMain != nullptr) color = pScene->lights.pMain->color;
    }
    const f32 scale = colorScale * intensity;
    pSkyObject->color = {color.x * scale, color.y * scale, color.z * scale};
    pSkyObject->colorScale = colorScale;
}

void WorldEnv::ApplyShadowFade(const RmRoot& root) {
    const f32 value = shadowFade > 0.0f ? (1.0f - shadowFade) * unkB70 : unkB70;
    if (!UpdateApplied(applied5c4, value)) return;
    if (const RmModelScene* pMainScene = *root.ppMainScene) {
        pMainScene->pObj19c0->unk5c4 = value;
        pMainScene->pObj19c0->unk5c8 = value;
    }
}

void WorldEnv::ApplyDepthShadow(RmScene& scene, const WorldEnvOverride& override) {
    f32 off = values.Get(0x49, 0);
    f32 scale = depthShadowScale;
    f32 value = unkB78;
    if (shadowFade > 0.0f) {
        const WmGlobalParam* pParam = &WmParamSet::GetGlobalParam();
        const f32 limit = agl::utl::GetInheritedValue(pParam, &WmGlobalParam::lightningShadowCurve,
                                                      &WmGlobalParam::ownLightningShadowCurve, WmGlobalParamTypeId)
                              .range;
        const f32 least = agl::utl::GetInheritedValue(pParam, &WmGlobalParam::unk88c, &WmGlobalParam::ownUnk88c,
                                                      WmGlobalParamTypeId);
        if (!(limit - lightningTime >= least) || !(lightningTime > 0.0f)) {
            scale -= shadowFade * scale;
            value = 0.0f;
        }
    }

    if (flagsCf8 & Flag_NoDepthShadow) {
        off = 0.0f;
        scale = 0.0f;
    } else if (override.flags & WorldEnvOverride::Flag_FullDepthShadow) {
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
    if ((isNewOff || isNewScale) && (scene.flags1178 & RmScene::Flag1178_OwnDepthShadow) == 0) {
        SetDepthShadowWords(scene, off, scale);
    }
    UpdateApplied(appliedUnkB78, value);
}

void WorldEnv::ApplyLocalShadowOverrides(LocalShadowManager& shadow) const {
    shadow.unkAb8 = GetEnvInt(values448, 0x40);
    shadow.unkAbc = values448.Get(0x41, 0);
    shadow.unkAc0 = values448.Get(0x42, 0);

    shadow.dirOverrideEnabled = values448.HasFlag(0x43);
    shadow.overrideDirection = {-0.0f, -1.0f, -0.0f};
    if (shadow.dirOverrideEnabled) shadow.overrideDirection = CalcDirection(values448.GetVector(0x44));

    shadow.windOn = values448.HasFlag(0x47);
    shadow.windBias = {0.0f, 0.0f};
    if (shadow.windOn) shadow.windBias = {values448.Get(0x48, 0), values448.Get(0x49, 0)};

    shadow.windIntensityPath = values448.HasFlag(0x45);
    shadow.downwardLight = 0;
    shadow.directionBlendUp = shadow.windIntensityPath ? values448.Get(0x46, 0) : 0.0f;

    shadow.fadeRangeOverride = values448.HasFlag(0x4a);
    shadow.overrideFadeStart = shadow.fadeRangeOverride ? values448.Get(0x4b, 0) : 50.0f;
    shadow.overrideFadeEnd = shadow.fadeRangeOverride ? values448.Get(0x4c, 0) : 80.0f;
}

void WorldEnv::ApplyLocalShadow(RmScene& scene, LocalShadowManager& shadow) {
    constexpr u32 Flag_Palette = 1u << 5;
    shadow.flags = values.GetFlag(0x4a, 0) ? shadow.flags | Flag_Palette : shadow.flags & ~Flag_Palette;
    shadow.unkB7c = values.Get(0x4b, 0);
    shadow.intensityBlend = values.Get(0x7f, 0);
    shadow.unkC38 = values.Get(0x80, 0);

    const bool isOverridden = values448.HasFlag(0x3f);
    if (isOverridden) ApplyLocalShadowOverrides(shadow);
    shadow.windMode = isOverridden;
    scene.unkEf0 = isOverridden ? values448.Get(0x4d, 0) : 0.0f;
}

void WorldEnv::ApplyA18(RmScene& scene) {
    EnvA18* pObject = scene.pA18;
    const bool isOverridden = pObject != nullptr && values448.HasFlag(0x4f);
    const bool isReplaced = isOverridden || (pObject != nullptr && values.GetFlag(0x58, 0));
    if (!isReplaced) {
        if (flags & Flag_A18Replaced) {
            pObject->unk138 = savedA18Unk138;
            pObject->unk160 = savedA18Unk160;
        }
        flags &= ~Flag_A18Replaced;
        return;
    }
    if ((flags & Flag_A18Replaced) == 0) {
        savedA18Unk138 = pObject->unk138;
        savedA18Unk160 = pObject->unk160;
    }
    flags |= Flag_A18Replaced;
    pObject->unk138 = isOverridden ? values448.GetVector(0x50) : values.GetVector(0x59, 0);
    pObject->unk160 = isOverridden ? values448.GetVector(0x51) : values.GetVector(0x5a, 0);
}

void WorldEnv::ApplyShadows(const WorldEnvOverride& override) {
    if (const RmModelScene* pMainScene = *s_pRmRoot->ppMainScene) {
        if (auto* pObject = reinterpret_cast<World19c0*>(pMainScene->pObj19c0)) {
            pObject->unk3a0 = {0.0f, 0.0f};
            pObject->unk420 = clouds.translation;
        }
    }
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr) return;
    ApplyShadowFade(*s_pRmRoot);
    ApplyDepthShadow(*pScene, override);
    if (pScene->pLocalShadow != nullptr) {
        ApplyLocalShadow(*pScene, *pScene->pLocalShadow);
    }
    const f32 value = HasOverrides() ? values448.Get(0x4e, 0) : 0.0f;
    if ((pScene->envFlags & EnvFlag::KeepsUnkEd0) == 0) pScene->unkEd0 = value;
    ApplyA18(*pScene);

    pScene->staticDepthShadowGaussianNum =
        GetParam(&WorldParam::staticDepthShadowGaussianNum, &WorldParam::ownStaticDepthShadowGaussianNum);
    pScene->staticDepthShadowClampMin =
        GetParam(&WorldParam::staticDepthShadowClampMin, &WorldParam::ownStaticDepthShadowClampMin);
    pScene->staticDepthShadowClampMax =
        GetParam(&WorldParam::staticDepthShadowClampMax, &WorldParam::ownStaticDepthShadowClampMax);
}

void WorldEnv::ApplyViews(const WorldEnvOverride& override) {
    RmScene* pScene = GetActiveScene(*s_pEnvPlayer);
    if (pScene == nullptr) return;
    if (const RmModelScene* pMainScene = *s_pRmRoot->ppMainScene) {
        const s32 viewCount = pMainScene->GetViewCount();
        for (s32 i = 0; i < viewCount; i++) {
            pScene->pItems[static_cast<u32>(i) < pScene->itemCount ? i : 0].unk590 = unkB7c;
        }
    }
    const f32 value = nn::util::math::isnan(override.sceneDb4) ? 1.0f : override.sceneDb4;
    if (UpdateApplied(appliedDb4, value) && s_pEnvPlayer->renderingMode == 0) pScene->unkDb4 = value;
}

f32 WorldEnv::CalcStarBrightness() const {
    if (state.skyMode != 1 && state.skyMode != 3) return 0.0f;
    const auto getSeconds = [](f32 WmGlobalParam::*pHours, u8 WmGlobalParam::*pOwn) {
        const WmGlobalParam* pParam = &WmParamSet::GetGlobalParam();
        return static_cast<s32>(agl::utl::GetInheritedValue(pParam, pHours, pOwn, WmGlobalParamTypeId) * 3600.0f);
    };
    const s32 comeOut = getSeconds(&WmGlobalParam::starFadeInBegin, &WmGlobalParam::ownStarFadeInBegin);
    const s32 areOut = comeOut + getSeconds(&WmGlobalParam::starFadeInHours, &WmGlobalParam::ownStarFadeInHours);
    const s32 fade = getSeconds(&WmGlobalParam::starFadeOutBegin, &WmGlobalParam::ownStarFadeOutBegin);
    const s32 areGone = fade + getSeconds(&WmGlobalParam::starFadeOutHours, &WmGlobalParam::ownStarFadeOutHours);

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

    const f32 clear = nn::util::Clamp(1.0f - values.Get(0x60, 0), 0.0f, 1.0f);   // (the clouds hide them)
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
    settings.color = values448.GetColor(0x5b);
    settings.shapeParam58 = GetEnvVector2(values448, 0x58);
    settings.shapeParam78 = GetEnvVector2(values448, 0x59);
    settings.shapeParam38.x = values448.Get(0x56, 0);
    settings.shapeParam38.y = values448.Get(0x57, 0);
    settings.blur = values448.Get(0x5a, 0);
    settings.shapeType = GetEnvInt(values448, 0x55);
    settings.blend = GetEnvInt(values448, 0x5c);
    settings.isOn = 1;
    settings.useColor = values448.HasFlag(0x54);
    settings.useBlur = values448.HasFlag(0x53);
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

    if (HasOverrides() && values448.HasFlag(0x52)) {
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
    const f32 rainExposure = values.Get(0x5e, 0);
    const f32 doubled = values.Get(0x65, 0) * 2.0f;
    const f32 weight = doubled > 1.0f ? 1.0f : doubled;
    const bool isNewExposure = UpdateApplied(appliedRainExposure, rainExposure);
    const bool isNewUnused = UpdateApplied(appliedRainUnused, 0.0f);
    const bool isNewWeight = UpdateApplied(appliedBlendWeight, weight);
    if (isNewExposure || isNewUnused || isNewWeight) {
        scene.rainExposureRate = rainExposure;
        scene.blendWeight = weight;
    }
    scene.humidityWetRatio = values.Get(0x7e, 0);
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
    const f32 ratio = values.Get(0x60, 0);
    if (!UpdateApplied(appliedCloudRatio, ratio)) return;
    RmParamSet& params = *scene.pParams978;
    scene.paramMutex.Lock();
    const s32 index = params.FindParam(scene.paramContext, "p_dynamic_cloud_ratio");
    if (index != -1) params.SetParam(scene.paramContext, index, nn::util::Clamp(1.0f - ratio, 0.0f, 1.0f));
    scene.paramMutex.Unlock();
}

void WorldEnv::ApplyOverrideWords(RmScene& scene) const {
    scene.hasOverride63 = values448.HasFlag(0x63);
    if (scene.hasOverride63) {
        scene.override64 = GetEnvVector2(values448, 0x64);
        scene.override65 = GetEnvVector2(values448, 0x65);
        scene.overrideColor66 = values448.GetColor(0x66);
    } else {
        scene.override64 = {0.0f, 0.0f};
        scene.override65 = {1.0f, 1.0f};
        scene.overrideColor66 = {1.0f, 1.0f, 1.0f, 1.0f};
    }
    scene.hasOverride67 = values448.HasFlag(0x67);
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
    if (UpdateApplied(appliedDa4, value)) pScene->unkDa4 = value;
    ApplyRain(*pScene);
    ApplyModelPart(*s_pWorldManager);
    ApplyCloudRatio(*pScene);
    if (EnvWhiteBalance* pWhiteBalance = pScene->pWhiteBalance) {
        pWhiteBalance->temperature = values.Get(0x2e, 0);
        pWhiteBalance->tint = values.Get(0x2f, 0);
    }
    pScene->causticsIntensity = values.Get(0x37, 0);
    pScene->causticsReflectionIntensity = values.Get(0x38, 0);
    pScene->unkDc4 = values.Get(0x39, 0);
    pScene->ssrIntensityScale = values.Get(0x3a, 0);
    pScene->timeHours = static_cast<f32>(state.timeOfDay) * (1.0f / 3600.0f);
    ApplyOverrideWords(*pScene);
}

void WorldEnv::Apply(const WorldEnvOverride& override) {
    nn::os::LockMutex(&mutex);
    if (flags & Flag_Active) {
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
