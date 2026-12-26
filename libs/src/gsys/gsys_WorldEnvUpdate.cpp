// The weather and the time's frame.
#include <algorithm>
#include <iterator>
#include <limits>

#include "gsys/gsys_WorldEnv.h"
#include "gsys/gsys_WorldMgr.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace Palette = EnvPaletteValue;

namespace {

constexpr f32 LeastExposure = 0.0001f;
constexpr f32 SkippedStep = 1.0f / 60.0f;   // a frame, while the time goes fast

f32 CalcExposureScale(f32 ev) {
    return 1.0f / nn::util::Max(nn::util::math::exp2(ev), LeastExposure);
}

/// Goes a part of the way in every frame: part is what is left of it after one. The step stays between two bounds
f32 EaseTowards(f32 value, f32 target, f32 part, f32 frames, f32 most, f32 least) {
    most *= frames;
    least *= frames;
    const f32 way = target - value;
    const f32 step = way * (1.0f - nn::util::math::pow(part, frames));
    if (step == 0.0f) return value;
    if (nn::util::math::fabs(step) >= least) return value + nn::util::Clamp(step, -most, most);
    return nn::util::math::fabs(way) < least ? target : value + nn::util::math::copysign(least, step);
}

}  // namespace

void WorldEnv::SetInput(const WorldEnvInput& input) {
    state = input.state;
    palette.type = input.palette.type;
    palette.name = input.palette.name;
    weather = input.weather;
    std::copy(std::begin(input.modelPartTransform), std::end(input.modelPartTransform), modelPartTransform);
    pModelPartName = input.pModelPartName;
    frameLightning = input.lightning;
}

void WorldEnv::UpdateExposure(RmScene& scene) {
    exposure = values.Get(Palette::ExposureValue, 0);
    baseExposureScale = CalcExposureScale(exposure);
    const f32 adjusted = GetAdjusted(Adjusted_Exposure);
    if (adjusted == appliedExposure) return;
    appliedExposure = nn::util::math::isnan(adjusted) ? 0.0f : adjusted;
    adjustedExposure = adjusted;
    exposureScale = CalcExposureScale(adjusted);
    if (NN_UTIL_HAS_ANY(scene.renderFlags, EnvRenderFlag::ApplyRenderingMode))
        unk6b8 = adjusted >= -1.0f ? nn::util::Min(adjusted, 0.0f) + 1.0f : 0.0f;
}

void WorldEnv::UpdateShade() {
    const f32 target = state.isShaded != 0 ? 1.0f : 0.0f;
    const f32 frames = state.frame.frames;
    if (state.isReset == 1) {
        shade = target;
    } else if (state.isSkipped == 1) {
        shade = StepTowards(shade, target, frames * SkippedStep);
    } else {
        shade = EaseTowards(shade, target, 0.9f, frames, 0.1f, 0.01f);
    }
}

bool WorldEnv::UpdateSettings(const EnvSettingsRequest& request) {
    if (request.name.isEmpty()) return false;
    f32 weight = 0.0f;
    if (!(request.frames >= 0.0f)) {
        weight = request.weight;
    } else if (overrideValues.next.IsSet() && overrideValues.next.name.isEqual(request.name)) {
        weight = nn::util::Clamp(state.frame.frames / request.frames + overrideValues.blend, 0.0f, 1.0f);
    }
    overrideValues.Set(request.previousName, request.name, weight,
                       NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::SettingsFromFile));
    return true;
}

void WorldEnv::UpdateSettings(const WorldEnvOverride& override) {
    if (state.pEvent != nullptr && UpdateSettings(state.pEvent->settings)) return;
    if (UpdateSettings(override.settings)) return;
    overrideValues.next.Clear();
    overrideValues.previous.Clear();
}

void WorldEnv::UpdateLightning(const WorldEnvLightning& strike) {
    const WmGlobalParam& global = WmParamSet::GetGlobalParam();
    const agl::utl::ParameterCurve& shadowCurve =
        global.LightningFlashProcessRate();
    if (strike.strikes & 1) {
        lightningDirection = strike.direction;
        lightningColor = strike.color;
        lightningTime = shadowCurve.range;
    }
    if (lightningTime > 0.0f) {
        const agl::utl::ParameterCurve& curve = global.LightningFlashEnvRate();
        const f32 time = shadowCurve.range - lightningTime;
        shadowFade = CalcParameterCurve(shadowCurve, time);
        lightning = CalcParameterCurve(curve, time);
        lightningTime -= state.frame.lightningStep;
    }
    skyFogOverride = lightning;
}

void WorldEnv::UpdateClouds(const WorldEnvInput& input, const WorldEnvOverride& override) {
    CloudWind wind;
    wind.frames = state.frame.frames;
    wind.direction = input.weather.windDirection;
    wind.speed = input.weather.windSpeed;
    if (NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::OwnCloudTranslation)) {
        wind.isTranslationSet = 1;
        wind.translation = ownCloudTranslation;
        flagsCf8 = flagsCf8 & ~WorldEnvFlag::OwnCloudTranslation;
    } else if (NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::CloudTranslation)) {
        wind.isTranslationSet = 1;
        wind.translation = override.cloudTranslation;
    }
    clouds.Update(wind);

    if (NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::RestartsClouds)) {
        clouds.Restart(ownCloudSeed, ownCloudPosition);
        flagsCf8 = flagsCf8 & ~WorldEnvFlag::RestartsClouds;
    } else if (NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::RestartsClouds)) {
        clouds.Restart(override.cloudSeed, override.cloudPosition);
    }
}

void WorldEnv::UpdateSunAndMoonFlags(const WorldEnvOverride& override) {
    unkB6c = 1.0f;
    const bool hasShadow = pParamResource->pParam->CloudShadowOnOff() != 0;
    const f32 shadow = values.Get(Palette::CloudShadowRate, 0);
    const bool isOff =
        NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::NoCloudShadow) ||
            NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::NoCloudShadow);
    cloudShadowRate = isOff || !hasShadow ? 0.0f : shadow;

    constexpr EnvWorldParamsFlag Shown = EnvWorldParamsFlag::ShowsSun | EnvWorldParamsFlag::ShowsMoon;
    constexpr EnvWorldParamsFlag InClouds = EnvWorldParamsFlag::SunInClouds | EnvWorldParamsFlag::MoonInClouds;
    constexpr EnvWorldParamsFlag WasInClouds = EnvWorldParamsFlag::WasSunInClouds | EnvWorldParamsFlag::WasMoonInClouds;
    if (NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::HidesSunAndMoon)) flags &= ~Shown;
    if (state.hidesSunAndMoon != 0)
        flags = flags & ~(EnvWorldParamsFlag::SunIsUp | EnvWorldParamsFlag::MoonIsUp | Shown);
    const auto wasInClouds = static_cast<EnvWorldParamsFlag>(static_cast<u32>(flags & InClouds) << 2);
    const bool isKept = NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::KeepsCloudFlags);
    const auto inClouds =
        static_cast<EnvWorldParamsFlag>(isKept ? 0 : static_cast<u32>(flags & Shown) << 3);
    flags = (flags & ~(InClouds | WasInClouds)) | inClouds | wasInClouds;
}

void WorldEnv::UpdateFades() {
    const f32 frames = state.frame.frames;
    const auto calc = [this, frames](f32 value, f32 target) {
        if (state.isReset == 1) return target;
        if (state.isSkipped == 1) return StepTowards(value, target, frames * SkippedStep);
        return EaseTowards(value, target, 0.99f, frames, 0.001f, 0.0001f);
    };
    depthShadowScale = calc(depthShadowScale, 0.0f);
    softShadowRate = calc(softShadowRate, values.Get(Palette::SoftShadowRate, 0));
}

void WorldEnv::UpdateDayParts() {
    constexpr DayWindow Day{19800, 50400};
    constexpr DayWindow Evening{70200, 9300};
    constexpr DayWindow Night{79500, 14100};
    constexpr DayWindow LateNight{7200, 3900};
    constexpr DayWindow Morning{11100, 8700};
    const s32 time = state.timeOfDay;
    const auto set = [this](const DayWindow& window, s32 seconds) {
        const f32 value = window.GetProgress(seconds) * 2.0f - 1.0f;
        dayParts.x = nn::util::Max(-value, 0.0f);
        dayParts.z = nn::util::Max(value, 0.0f);
        dayParts.y = 1.0f - (dayParts.x + dayParts.z);
    };
    if (Day.Contains(time)) {
        set(Day, time);
    } else if (Evening.Contains(time)) {
        dayParts = {0.0f, 0.0f, 1.0f};
    } else if (Night.Contains(time)) {
        set(Night, time);
    } else if (LateNight.Contains(time)) {
        dayParts = {0.0f, 0.0f, 1.0f};
    } else if (Morning.Contains(time)) {
        dayParts = {1.0f, 0.0f, 0.0f};
    }
}

void WorldEnv::UpdateSkyFogLimit(const WorldEnvOverride& override) {
    const bool isLimited = NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::SkyFogLimit);
    if (isLimited) {
        skyFogLimitSpeed = override.skyFogLimitSpeed;
        skyFogMaxDensity = override.skyFogMaxDensity;
        skyFogUnk8c = override.skyFogUnk8c;
        skyFogMinEnd = override.skyFogMinEnd;
        skyFogMinStart = override.skyFogMinStart;
    }
    skyFogLimit = StepTowards(skyFogLimit, isLimited ? 1.0f : 0.0f, state.frame.frames * skyFogLimitSpeed);
}

void WorldEnv::ForgetApplied() {
    constexpr f32 kNone = std::numeric_limits<f32>::quiet_NaN();
    nn::os::LockMutex(&mutex);
    for (f32* pValue : {&appliedLightDarkness, &appliedDiffuseAmbient, &appliedSpecularAmbient, &appliedReservedCa4, &appliedExposure,
                        &appliedRainExposure, &appliedRainUnused, &appliedBlendWeight, &appliedCloudRatio, &appliedCloudShadowRate,
                        &appliedDepthShadowOff, &appliedDepthShadowScale, &appliedSoftShadowRate, &appliedDb4}) {
        *pValue = kNone;
    }
    nn::os::UnlockMutex(&mutex);
}

void WorldEnv::Update(const WorldEnvInput& input,
                      const WorldEnvOverride& override) {
    nn::os::LockMutex(&mutex);
    SetInput(input);
    UpdateDay();
    UpdateSunMotion();
    if (NN_UTIL_HAS_ANY(flags, EnvWorldParamsFlag::Active)) {
        SelectPalettes(override);
        UpdateExposure(*s_pEnvPlayer->pScene);
        UpdateShade();
        UpdateSettings(override);
        UpdateLightning(input.lightning);
        UpdateMainLight(state.frame.hasDirection == 1 ? UpdateFixedDirection() : UpdateTimeDirection());
        UpdateSkyObject(override);
        UpdateClouds(input, override);
        UpdateSunAndMoonFlags(override);
        UpdateFades();
        UpdateDayParts();
        UpdateSkyFogLimit(override);
        dofHeat += 0.001f + 0.004f * s_pWorldMgr->random.GetF32();
        UpdateDof(override);
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
