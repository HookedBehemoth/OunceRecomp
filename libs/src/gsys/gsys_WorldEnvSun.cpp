// Where the sun, the moon and the main light are.
#include <limits>
#include <numbers>

#include "gsys/gsys_WorldEnv.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Vector.h"

namespace gsys {

namespace Palette = EnvPaletteValue;
namespace Settings = EnvSettingsValue;

namespace {

using nn::util::Float3;

constexpr f32 Pi = std::numbers::pi_v<f32>;
constexpr f32 DegreesToRadians = Pi / 180.0f;
constexpr f32 SmoothedStep = 0.05f;        // a frame
constexpr f32 SkippedLightStep = 1.0f / 30.0f;
constexpr f32 LightStep = 0.0065f;
constexpr f32 LightTolerance = 0.0001f;
constexpr f32 FarTurnCosine = 0.5f;

f32 Dot(const Float3& a, const Float3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Float3 Negate(const Float3& v) {
    return {-v.x, -v.y, -v.z};
}

/// The vector turned by the quaternion of an axis and half an angle
Float3 Turn(const Float3& v, const Float3& axis, f32 halfAngle) {
    const f32 sin = nn::util::math::sin(halfAngle);
    const f32 w = nn::util::math::cos(halfAngle);
    const f32 x = axis.x * sin;
    const f32 y = axis.y * sin;
    const f32 z = axis.z * sin;
    return {v.x * (1.0f - 2.0f * y * y - 2.0f * z * z) + v.y * (2.0f * x * y - 2.0f * z * w) +
                v.z * (2.0f * x * z + 2.0f * y * w),
            v.x * (2.0f * x * y + 2.0f * z * w) + v.y * (1.0f - 2.0f * x * x - 2.0f * z * z) +
                v.z * (2.0f * y * z - 2.0f * x * w),
            v.x * (2.0f * x * z - 2.0f * y * w) + v.y * (2.0f * y * z + 2.0f * x * w) +
                v.z * (1.0f - 2.0f * x * x - 2.0f * y * y)};
}

constexpr Float3 AxisX{1.0f, 0.0f, 0.0f};
constexpr Float3 AxisY{0.0f, 1.0f, 0.0f};
constexpr Float3 Back{0.0f, 0.0f, -1.0f};

/// Half an angle about x, then about y
Float3 TurnBack(f32 halfPitch, f32 halfYaw) {
    return Turn(Turn(Back, AxisX, halfPitch), AxisY, halfYaw);
}

/// How far the body is on its way: 0 to 1 in its time. Outside it goes on from 1, and at half of the rest it starts
/// again from below 0
f32 CalcWay(const DayWindow& window, s32 time) {
    if (window.Contains(time)) return window.GetProgress(time);
    const DayWindow rest = DayWindow::Between(window.begin + window.length, window.begin);
    const f32 progress = rest.GetProgress(time);
    const f32 ratio = static_cast<f32>(rest.length) / static_cast<f32>(window.length);
    return progress < 0.5f ? progress * ratio + 1.0f : ratio * (progress - 1.0f);
}

/// The angle on the way, which the modifier bends (1: not)
f32 BendAngle(f32 angle, f32 modify) {
    if (angle < Pi / 2.0f) return nn::util::math::atan(nn::util::math::tan(angle) * modify);
    const bool isPastNoon =
        angle > Pi / 2.0f && nn::util::math::fabs(angle - Pi / 2.0f) > std::numeric_limits<f32>::epsilon();
    return isPastNoon ? Pi - nn::util::math::atan(nn::util::math::tan(Pi - angle) * modify) : angle;
}

Float3 CalcBodyDirection(const Float3& base, const Float3& axis, f32 way, f32 modify) {
    return Turn(base, axis, BendAngle(way * Pi, modify) * -0.5f);
}

Float3 FromAngles(f32 pitch, f32 yaw) {
    return {nn::util::math::sin(yaw) * nn::util::math::cos(pitch), nn::util::math::sin(pitch), nn::util::math::cos(yaw) * nn::util::math::cos(pitch)};
}

Float3 MoveTowards(const Float3& from, const Float3& to, f32 step) {
    const Float3 way{to.x - from.x, to.y - from.y, to.z - from.z};
    const f32 length = nn::util::math::sqrt(Dot(way, way));
    if (!(step < length)) return to;
    const f32 scale = 1.0f / length;
    return {from.x + scale * way.x * step, from.y + scale * way.y * step, from.z + scale * way.z * step};
}

struct TwilightPart {
    DayWindow window;
    bool falls;
};

f32 CalcTwilight(const TwilightPart (&parts)[4], s32 time) {
    for (const TwilightPart& part : parts) {
        if (!part.window.Contains(time)) continue;
        const f32 progress = part.window.GetProgress(time);
        return part.falls ? 1.0f - progress : progress;
    }
    return 0.0f;
}

}  // namespace

f32 MainLightState::DotDirection(const Target& target) const {
    return Dot(direction, target.direction);
}

void MainLightState::SetTarget(const Target& target) {
    direction = target.direction;
    toLight = Negate(target.direction);
    intensity = target.intensity;
}

void MainLightState::Update(const Target& target, f32 frames, f32 turnFrames, bool isFixedNow, bool jumps,
                            bool isSkipped) {
    const f32 rate = isSkipped ? SkippedLightStep : LightStep;
    const nn::util::Float4 previousColor = color;
    color = target.color;
    if (jumps || state == State_Start) {
        if (jumps) darkness = 0.0f;
        state = State_On;
        isFixed = isFixedNow;
        SetTarget(target);
        return;
    }
    switch (state) {
    case State_On: {
        darkness = 0.0f;
        turnsFar = 0;
        bool goesOut = false;
        if (!isFixedNow) {
            turnsFar = DotDirection(target) < FarTurnCosine;
            goesOut = turnsFar || isFixed == 1;
        } else {
            goesOut = nn::util::math::fabs(target.direction.x - direction.x) > LightTolerance ||
                      nn::util::math::fabs(target.direction.y - direction.y) > LightTolerance ||
                      nn::util::math::fabs(target.direction.z - direction.z) > LightTolerance;
        }
        isFixed = isFixedNow;
        if (goesOut) {
            state = State_GoesOut;
            return;
        }
        SetTarget(target);
        return;
    }
    case State_GoesOut:
        if (isFixedNow) turnsFar = 0;
        darkness += rate * (turnsFar ? turnFrames : frames);
        if (!(darkness > 1.0f)) return;
        darkness = 1.0f;
        state = State_ComesBack;
        followsTime = !isFixedNow;
        SetTarget(target);
        return;
    case State_ComesBack: {
        bool takesTarget = false;
        if (!isFixedNow) {
            takesTarget = followsTime == 1 && !(DotDirection(target) < FarTurnCosine);
        } else {
            turnsFar = 0;
            if ((followsTime & 1) == 0 && direction.x == target.direction.x && direction.y == target.direction.y &&
                direction.z == target.direction.z) {
                takesTarget = previousColor.x == color.x && previousColor.y == color.y && previousColor.z == color.z &&
                              previousColor.w == color.w && intensity == target.intensity;
            }
        }
        darkness -= rate * (turnsFar ? turnFrames : frames);
        if (darkness < 0.0f) {
            darkness = 0.0f;
            state = State_On;
        }
        if (takesTarget) SetTarget(target);
        return;
    }
    default:
        return;
    }
}

/// When the sun and the moon are up
void WorldEnv::UpdateDay() {
    if (pParamResource == nullptr || pParamResource->pParam == nullptr) return;
    s32 sunrise = pParamResource->pParam->Inherited<&WorldParam::sunriseHour>() * 3600 +
                  pParamResource->pParam->Inherited<&WorldParam::sunriseMinute>() * 60;
    const s32 sunset = pParamResource->pParam->Inherited<&WorldParam::sunsetHour>() * 3600 +
                       pParamResource->pParam->Inherited<&WorldParam::sunsetMinute>() * 60;
    if (sunrise == sunset) sunrise -= 1;
    sunTime = DayWindow::Between(sunrise, sunset);
    const s32 moonrise = sunset + WmParamSet::GetGlobalParam().Inherited<&WmGlobalParam::moonRiseMinutes>() * 60;
    const s32 moonset = sunrise + WmParamSet::GetGlobalParam().Inherited<&WmGlobalParam::moonSetMinutes>() * 60;
    moonTime = DayWindow::Between(moonrise, moonset);
}

void WorldEnv::UpdateSunMotion() {
    const WorldSunMotion& motion = state.frame.sunMotion;
    sunAxis = TurnBack(Pi / 4.0f + motion.sunElevation * 0.5f, -Pi / 4.0f - motion.azimuth * 0.5f);
    moonAxis = TurnBack(Pi / 4.0f + motion.moonElevation * 0.5f, -Pi / 4.0f - motion.azimuth * 0.5f);
    noonBase = TurnBack(0.0f, motion.azimuth * -0.5f);
}

/// isVisible: not under the horizon
Float3 WorldEnv::CalcSunDirection(bool isVisible) const {
    const f32 way = CalcWay(sunTime, state.timeOfDay);
    return CalcBodyDirection(noonBase, sunAxis, isVisible ? nn::util::Clamp(way, 0.0f, 1.0f) : way,
                             state.frame.sunMotion.sunModify);
}

Float3 WorldEnv::CalcMoonDirection(bool isVisible) const {
    const f32 way = CalcWay(moonTime, state.timeOfDay);
    return CalcBodyDirection(noonBase, moonAxis, isVisible ? nn::util::Clamp(way, 0.0f, 1.0f) : way,
                             state.frame.sunMotion.moonModify);
}

Float3 WorldEnv::CalcLightDirection() const {
    Float3 direction = moonTime.Contains(state.timeOfDay) ? CalcMoonDirection(true) : CalcSunDirection(true);
    direction.y = nn::util::Max(direction.y, nn::util::math::sin(state.frame.sunMotion.minLightElevation));
    return Negate(sead::NormalizeVector(direction));
}

WorldEnv::LightMotion WorldEnv::UpdateFixedDirection() {
    LightMotion motion{true, state.isReset != 0};
    Float3 direction = state.frame.direction;
    if (values.GetFlag(Palette::HasSunAngles, 0)) {
        const f32 yaw = values.Get(Palette::SunAzimuth, 0) * DegreesToRadians;
        const f32 pitch = values.Get(Palette::SunElevation, 0) * DegreesToRadians;
        direction = FromAngles(pitch, yaw);
        motion.jumps = values.jumps != 0 || state.isReset != 0;
    }
    sunDirection = direction;
    lightDirection = Negate(direction);
    sunMoonSwitch = 0.0f;
    sunMoonSwitchRest = 1.0f;
    twilight = 0.0f;

    flags = flags & ~(EnvWorldParamsFlag::SunIsUp | EnvWorldParamsFlag::MoonIsUp | EnvWorldParamsFlag::ShowsSun |
                      EnvWorldParamsFlag::ShowsMoon);
    if (state.fixedBody == WorldEnvInput::FixedBody_Sun)
        flags = flags | (EnvWorldParamsFlag::SunIsUp | EnvWorldParamsFlag::ShowsSun);
    if (state.fixedBody == WorldEnvInput::FixedBody_Moon)
        flags = flags | (EnvWorldParamsFlag::MoonIsUp | EnvWorldParamsFlag::ShowsMoon);
    sunVisibleDirection = state.fixedBody != WorldEnvInput::FixedBody_Sun ? Negate(direction) : direction;
    moonVisibleDirection = Negate(sunVisibleDirection);
    skyObjectTarget = sunVisibleDirection;
    moonDirection = moonVisibleDirection;
    return motion;
}

/// Around the sunrise and the sunset
void WorldEnv::UpdateTwilight() {
    const s32 time = state.timeOfDay;
    const s32 length = WmParamSet::GetGlobalParam().Inherited<&WmGlobalParam::twilightMinutes>();
    const s32 half = length / 2 * 60;
    const s32 sunset = sunTime.begin + sunTime.length;
    const s32 moonset = moonTime.begin + moonTime.length;
    const TwilightPart parts[] = {{DayWindow::Between(sunset - half, sunset), false},
                                  {DayWindow::Between(moonTime.begin, moonTime.begin + half), true},
                                  {DayWindow::Between(moonset - half, moonset), false},
                                  {DayWindow::Between(sunTime.begin, sunTime.begin + half), true}};
    sunMoonSwitch = CalcTwilight(parts, time);
    sunMoonSwitchRest = 1.0f - sunMoonSwitch;

    const s32 whole = length * 60;
    const TwilightPart moonParts[] = {{DayWindow::Between(moonTime.begin - whole, moonTime.begin), false},
                                      {DayWindow::Between(moonTime.begin, moonTime.begin + whole), true},
                                      {DayWindow::Between(moonset - whole, moonset), false},
                                      {DayWindow::Between(moonset, moonset + whole), true}};
    twilight = CalcTwilight(moonParts, time);
}

WorldEnv::LightMotion WorldEnv::UpdateTimeDirection() {
    LightMotion motion{false, state.isReset != 0 || values.jumps != 0};
    skyObjectTarget = CalcSunDirection(false);
    sunVisibleDirection = CalcSunDirection(true);
    moonDirection = CalcMoonDirection(false);
    moonVisibleDirection = CalcMoonDirection(true);
    const bool isMoonTime = moonTime.Contains(state.timeOfDay);
    const bool isSunTime = sunTime.Contains(state.timeOfDay);
    flags = flags & ~(EnvWorldParamsFlag::SunIsUp | EnvWorldParamsFlag::MoonIsUp);
    if (!isMoonTime) flags = flags | EnvWorldParamsFlag::SunIsUp;
    if (!isSunTime) flags = flags | EnvWorldParamsFlag::MoonIsUp;
    lightDirection = CalcLightDirection();
    sunDirection = isMoonTime ? moonVisibleDirection : sunVisibleDirection;
    UpdateTwilight();

    flags = flags & ~(EnvWorldParamsFlag::ShowsSun | EnvWorldParamsFlag::ShowsMoon);
    if (!values.GetFlag(Palette::HasSunAngles, 0)) {
        if (!isMoonTime) flags = flags | EnvWorldParamsFlag::ShowsSun;
        if (!isSunTime) flags = flags | EnvWorldParamsFlag::ShowsMoon;
        return motion;
    }
    const f32 pitch = values.Get(Palette::SunElevation, 0) * DegreesToRadians;
    const f32 yaw = values.Get(Palette::SunAzimuth, 0) * DegreesToRadians;
    sunVisibleDirection = FromAngles(pitch, yaw);
    Float3 direction = sunVisibleDirection;
    direction.y = nn::util::Max(direction.y, nn::util::math::sin(state.frame.sunMotion.minLightElevation));
    lightDirection = Negate(sead::NormalizeVector(direction));
    sunDirection = sunVisibleDirection;
    moonVisibleDirection = Negate(sunVisibleDirection);
    skyObjectTarget = sunVisibleDirection;
    sunMoonSwitch = 0.0f;
    sunMoonSwitchRest = 1.0f;
    twilight = 0.0f;
    flags = flags | EnvWorldParamsFlag::ShowsSun;
    motion.isFixed = true;
    return motion;
}

/// The override settings' or the world's own angles
void WorldEnv::SetOverrideDirection() {
    f32 yaw = nn::util::math::atan2(sunDirection.x, sunDirection.z);
    f32 pitch = nn::util::math::atan2(sunDirection.y,
                           nn::util::math::sqrt(sunDirection.x * sunDirection.x + sunDirection.z * sunDirection.z));
    if (overrideValues.HasFlag(Settings::IsDirectSunAzimuth)) yaw = overrideValues.Get(Settings::DirectSunAzimuth, 0);
    if (NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::OwnLightYaw)) yaw = ownLightYaw * DegreesToRadians;
    if (NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::TurnsLight)) {
        f32 turn = ownLightTurn + ownLightYawStep * state.frame.frames;
        if (turn > 360.0f) turn -= 360.0f;
        if (turn < 360.0f) turn += 360.0f;
        yaw = turn * DegreesToRadians;
        ownLightTurn = turn;
    }
    if (overrideValues.HasFlag(Settings::IsDirectSunElevation))
        pitch = overrideValues.Get(Settings::DirectSunElevation, 0);
    if (NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::OwnLightPitch)) pitch = ownLightPitch * DegreesToRadians;
    sunDirection = FromAngles(pitch, yaw);
    lightDirection = Negate(sunDirection);
    SetOverrideSkyDirections();
    if (overrideValues.HasFlag(Settings::IsDirectSunElevationClamp)) {
        lightDirection.y =
            nn::util::Min(lightDirection.y,
                          -nn::util::math::sin(overrideValues.Get(Settings::DirectSunElevationClamp, 0)));
        lightDirection = sead::NormalizeVector(lightDirection);
    }
}

void WorldEnv::SetOverrideSkyDirections() {
    sunVisibleDirection = moonTime.Contains(state.timeOfDay) ? lightDirection : sunDirection;
    skyObjectTarget = sunVisibleDirection;
    moonVisibleDirection = Negate(sunVisibleDirection);
    moonDirection = Negate(skyObjectTarget);
    sunMoonSwitch = 0.0f;
    sunMoonSwitchRest = 1.0f;
    twilight = 0.0f;
}

void WorldEnv::UpdateMainLight(LightMotion motion) {
    const WmGlobalParam& global = WmParamSet::GetGlobalParam();
    if (lightning > 0.0f) {
        lightDirection = lightningDirection;
        motion.isFixed = true;
        motion.jumps = true;
    } else {
        const f32 limit = global.Inherited<&WmGlobalParam::lightningShadowCurve>()
                              .range;
        const f32 least = global.Inherited<&WmGlobalParam::lightningFlashImTransRemainTime>();
        if (shadowFade >= 1.0f && limit - lightningTime >= least) motion.jumps = true;
    }

    const bool wasOverridden = NN_UTIL_HAS_ANY(flags, EnvWorldParamsFlag::LightOverridden);
    flags = flags & ~EnvWorldParamsFlag::LightOverridden;
    if (overrideValues.HasFlag(Settings::IsDirectSunAzimuth) ||
        overrideValues.HasFlag(Settings::IsDirectSunElevation) ||
        NN_UTIL_HAS_ANY(flagsCf8, WorldEnvFlag::OwnLightYaw | WorldEnvFlag::OwnLightPitch | WorldEnvFlag::TurnsLight)) {
        SetOverrideDirection();
        flags = flags | EnvWorldParamsFlag::LightOverridden;
        motion.isFixed = true;
        motion.jumps = true;
    }
    if ((state.frame.jumpsLight & 1) || wasOverridden) motion.jumps = true;

    if (!motion.jumps && motion.isFixed) {
        const f32 step = state.frame.frames * SmoothedStep;
        sunTarget = MoveTowards(sunTarget, skyObjectTarget, step);
        moonTarget = MoveTowards(moonTarget, moonDirection, step);
    } else {
        sunTarget = skyObjectTarget;
        moonTarget = moonDirection;
    }

    MainLightState::Target target;
    target.direction = lightDirection;
    target.color = values.GetColor(Palette::BgDifColor, 0);
    target.intensity = values.Get(Palette::BgDifIntensity, 0) * exposureScale;
    mainLight.Update(target, state.frame.frames, state.frame.directLightStep, motion.isFixed, motion.jumps,
                     (state.isSkipped & 1) != 0);
}

void WorldEnv::UpdateSkyObject(const WorldEnvOverride& override) {
    const s32 begin = sunTime.begin + WmParamSet::GetGlobalParam().Inherited<&WmGlobalParam::skyObjectStartMinutes>() * 60;
    const s32 end = sunTime.begin + sunTime.length +
                    WmParamSet::GetGlobalParam().Inherited<&WmGlobalParam::skyObjectFadeEndMinutes>() * 60;
    flags = flags & ~EnvWorldParamsFlag::ShowsSkyObject;
    if (!NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::HidesSkyObject) &&
        DayWindow::Between(begin, end).Contains(state.timeOfDay))
        flags = flags | EnvWorldParamsFlag::ShowsSkyObject;
}

}  // namespace gsys
