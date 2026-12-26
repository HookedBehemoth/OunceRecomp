#include "gsys/gsys_EnvValues.h"

#include "gsys/gsys_Env.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "nn/util/util_Math.h"
#include "ounce/ounce_WorldFreeze.h"

namespace gsys {

namespace Palette = EnvPaletteValue;

namespace {

constexpr f32 MinValue = 1.1920929e-07f;
constexpr f32 Log2PerLog = 1.442695f;   // 1 / ln 2
constexpr f32 BlendPower = 0.01f;

f32 BlendLog(f32 previous, f32 next, f32 blend) {
    const f32 from = nn::util::math::log(nn::util::math::fmax(previous, MinValue)) * Log2PerLog;
    const f32 to = nn::util::math::log(nn::util::math::fmax(next, MinValue)) * Log2PerLog;
    return nn::util::math::exp2(from + (to - from) * blend);
}

f32 BlendPowers(f32 previous, f32 next, f32 blend) {
    const f32 low = previous < next ? previous : next;
    const f32 high = previous > next ? previous : next;
    if (!(nn::util::math::fabs(low - high) > MinValue)) return next;
    const f32 range = high - low;
    const f32 from = nn::util::math::pow((previous - low) / range, BlendPower);
    const f32 to = nn::util::math::pow((next - low) / range, BlendPower);
    return low + range * nn::util::math::pow(from + (to - from) * blend, 100.0f);
}

f32 ValueOrOne(f32 value) {
    return nn::util::math::isnan(value) ? 1.0f : value;
}

}  // namespace

f32 BlendEnvValues(EnvBlendType type, f32 previous, f32 next, f32 blend) {
    switch (type) {
    case EnvBlendType::Linear:
        return previous + (next - previous) * blend;
    case EnvBlendType::Step:
        return blend <= 0.5f ? previous : next;
    case EnvBlendType::Log:
        return BlendLog(previous, next, blend);
    case EnvBlendType::Power:
        return BlendPowers(previous, next, blend);
    case EnvBlendType::Luminance:
        break;
    }
    return next;
}

f32 SceneEnvValues::Blend(s32 index, u32 kind) const {
    const EnvValueSource& from = pPrevious != nullptr ? *pPrevious : *pBase;
    const EnvValueSource& to = pNext != nullptr ? *pNext : *pBase;
    if (blend <= 0.0f) return from.GetValue(index, kind);
    if (blend >= 1.0f) return to.GetValue(index, kind);

    const f32 previous = from.GetValue(index, kind);
    const f32 next = to.GetValue(index, kind);
    return BlendEnvValues(GetEnvBlendType(index), previous, next, blend);
}

f32 SceneEnvValues::Get(s32 index, u32 kind) {
    nn::os::LockMutex(&mutex);
    f32 value = 1.0f;
    if (pBase != nullptr) {
        // (these never blend)
        const bool isNextOnly = index == Palette::SunElevation || index == Palette::SunAzimuth ||
                                index == Palette::RainRatio || index == Palette::SnowRatio;
        if (isNextOnly) {
            value = (pNext != nullptr ? pNext : pBase)->GetValue(index, kind);
        } else if (index == Palette::CloudAlphaMulRate) {
            value = pBase->GetValue(index, kind);
        } else {
            value = Blend(index, kind);
        }
    }
    nn::os::UnlockMutex(&mutex);
    return value;
}

f32 EnvWorldParams::GetExposure() {
    const RmScene& scene = *s_pEnvPlayer->pScene;
    f32 value = exposure;
    if (NN_UTIL_HAS_ANY(scene.renderFlags, EnvRenderFlag::ApplyRenderingMode)) {
        SceneShadingAnalyzer& light = *scene.pShadingAnalyzer;
        light.baseEv = exposure;
        light.weightA = values.GetOfGame(Palette::ExposureShadowCorrect, 0);
        light.weightB = values.GetOfGame(Palette::ExposureBakeLightCorrect, 0);
        const f32 lowB = values.GetOfGame(Palette::ExposureBakeLightMinLuminance, 0);
        const f32 highB = values.GetOfGame(Palette::ExposureBakeLightMaxLuminance, 0);
        light.lowB = lowB;
        light.highB = highB;
        if (NN_UTIL_HAS_ANY(light.fixedFlags, SceneShadingFixedFlag::Ev)) {
            value = light.fixedEv;
        } else if (NN_UTIL_HAS_ANY(light.fixedFlags, SceneShadingFixedFlag::UseAverages)) {
            // (what the eye has adapted to: held in a run that stands still; DEVIATION(world-freeze))
            ounce::WorldFreeze& freeze = ounce::GetWorldFreeze();
            value = nn::util::math::fma(freeze.GetAverage(0, light.averageA.mean), light.weightA, light.baseEv);
            value = nn::util::math::fma(freeze.GetAverage(1, light.averageB.mean), light.weightB, value);
        } else {
            value = light.baseEv;
        }
        value = ValueOrOne(value);
    }
    return ValueOrOne(overrideValues.GetValueOfGame(DemoPaletteIndex::ExposureCompensation)) + value;
}

f32 EnvWorldParams::GetAdjusted(s32 index) {
    switch (index) {
    case Adjusted_MaxWindPower:
        return values.GetOfGame(Palette::MaxWindPower, 0);
    case Adjusted_MinWindPower:
        return values.GetOfGame(Palette::MinWindPower, 0);
    case Adjusted_Exposure:
        return GetExposure();
    case Adjusted_RainRatio:
        return values.GetOfGame(Palette::RainRatio, 0);
    case Adjusted_SnowRatio:
        return values.GetOfGame(Palette::SnowRatio, 0);
    case Adjusted_CloudyRatio:
        return values.GetOfGame(Palette::CloudyRatio, 0);
    }
    return 0.0f;
}

}  // namespace gsys
