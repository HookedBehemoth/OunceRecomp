#include "gsys/gsys_World.h"

#include <cstring>
#include <limits>

#include "engine/engine_Calls.h"
#include "nn/util/util_Math.h"
#include "ounce/ounce_WorldFreeze.h"

namespace gsys {

namespace {

s32 GetTimeOfDay(s32 time) {
    const s32 rest = time % WorldClock::SecondsPerDay;
    return rest < 0 ? rest + WorldClock::SecondsPerDay : rest;
}

/// The game's defaults, for what a frame does not give
WorldEnvInput MakeInput() {
    constexpr f32 kNone = std::numeric_limits<f32>::quiet_NaN();
    WorldEnvInput input;
    input.state.frame.skyObjectOrigin.x = kNone;
    input.state.frame.sunMotion = {1.5707964f, 0.7377508f, 0.82903147f, 0.5527458f, -1.5707964f, 1.0f, 1.0f};
    input.state.frame.direction = {1.0f, 0.0f, 0.0f};
    input.weather.windDirection = {1.0f, 0.0f};
    constexpr f32 kIdentity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    static_assert(sizeof(kIdentity) == sizeof(input.modelPartTransform));
    std::memcpy(input.modelPartTransform, kIdentity, sizeof(kIdentity));
    input.pModelPartName = engine::pEmptyString;
    input.lightning.direction.x = kNone;
    input.lightning.color = {0.0f, 0.0f, 0.0f, 1.0f};
    return input;
}

/// The sun's path, or the one direction that the parameter gives
void SetLightMotion(WorldEnvFrame* pFrame, const WorldParam& param) {
    if (param.IsSolarMotion()) {
        pFrame->sunMotion = {param.SunRiseAzimuth(),        param.SunElevation(),
                             param.MoonElevation(),         param.MainLightMinElevation(),
                             param.SkyScatterLightMinElevation(), param.SunMotionModify(),
                             param.MoonMotionModify()};
        return;
    }
    const f32 azimuth = param.MainLightAzimuth();
    const f32 elevation = param.MainLightElevation();
    pFrame->hasDirection = 1;
    const f32 across = nn::util::math::cos(elevation);
    pFrame->direction.y = nn::util::math::sin(elevation);
    pFrame->direction.x = nn::util::math::sin(azimuth) * across;
    pFrame->direction.z = nn::util::math::cos(azimuth) * across;
}

}  // namespace

s32 WorldClock::GetShownTime() const {
    const s32 now = GetTime();
    if (!(blend < 1.0f)) return now;
    s32 way = GetTimeOfDay(now) - GetTimeOfDay(blendStart);
    if (way < 0) way += SecondsPerDay;
    return blendStart + static_cast<s32>(blend * static_cast<f32>(way));
}

void World::UpdateEnv(const WorldFrame& frame, const WorldEnvOverride& override) {
    if (!NN_UTIL_HAS_ANY(flags, WorldFlag::Active) || pParam == nullptr || pParam->pParam == nullptr) return;
    const WorldParam& param = *pParam->pParam;
    WorldEnvInput input = MakeInput();

    WorldEnvState& state = input.state;
    state.isReset = NN_UTIL_HAS_ANY(flags, WorldFlag::IsReset | WorldFlag::HasStarted | WorldFlag::ResetsAfterFrames);
    state.wasReset = NN_UTIL_HAS_ANY(flags, WorldFlag::ResetsAfterFrames);
    state.isTimeSet = frame.isTimeSet;
    state.pEvent = frame.pEvent;
    state.skyMode = param.WorldType();
    state.timeOfDay = pClock->GetShownTime();
    state.fixedBody = pClock->fixedBody;
    state.frame.jumpsLight = pClock->GetTime() != state.timeOfDay;
    state.frame.frames = frame.frames;
    state.frame.lightningStep = frame.step;
    state.frame.directLightStep = frame.timeFrames;
    state.frame.position = position;
    state.frame.skyObjectOrigin = skyObjectOrigin;
    SetLightMotion(&state.frame, param);

    WorldEnvWeather& weather = input.weather;
    const auto store = [this](f32* pOut, s32 index) {
        const nn::util::Float4 color = GetWeatherColor(index);
        pOut[0] = color.x, pOut[1] = color.y, pOut[2] = color.z, pOut[3] = color.w;
    };
    store(&weather.firstColors[0], 4);
    store(&weather.firstColors[4], 5);
    const u64 pair = GetWeatherPair(3);
    std::memcpy(weather.pair, &pair, sizeof(pair));
    for (s32 i = 0; i < 4; ++i) store(&weather.colors[i * 4], 6 + i);
    weather.windDirection = windDirection;
    weather.windSpeed = windSpeed;
    FinishInput(input, frame, override);

    // (a reset, as a load asks for, that jumps to the lights, and two minutes of frames, past the slowest palette. The environment eases
    // towards its targets by a share of the frames, so without them it kept what ran before; DEVIATION(world-freeze))
    if (ounce::GetWorldFreeze().IsResetting()) {
        state.isReset = 1;
        state.frame.jumpsLight = 1;
        state.frame.frames = 3600.0f;
    }
    env.UpdateOfGame(input, override);
}

}  // namespace gsys
