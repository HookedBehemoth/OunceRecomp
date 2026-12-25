#include "gsys/gsys_EnvPalette.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace Palette = EnvPaletteValue;
namespace Settings = EnvSettingsValue;

namespace {

using nn::util::Float3;
using nn::util::Float4;

constexpr f32 MinValue = 1.1920929e-07f;
constexpr f32 Log2PerLog = 1.442695f;   // 1 / ln 2
constexpr f32 MinTangent = 9.0949470e-14f;
constexpr f32 TintScale = 0.05f;
constexpr f64 MinDenominator = 1e-6;

constexpr s32 NextOnlyColor = Palette::BloomLayerColor;

f32 Lerp(f32 from, f32 to, f32 t) {
    return from + (to - from) * t;
}

Float4 LerpColor(const Float4& from, const Float4& to, f32 t) {
    return {Lerp(from.x, to.x, t), Lerp(from.y, to.y, t), Lerp(from.z, to.z, t), Lerp(from.w, to.w, t)};
}

f32 GetLuminance(const Float4& color) {
    return 0.298912f * color.x + 0.586611f * color.y + 0.114478f * color.z;
}

/// The intensity (w) that makes the brightness go straight from one to the other
f32 BlendIntensity(const Float4& from, f32 fromIntensity, const Float4& to, f32 toIntensity, f32 blend,
                   const Float4& color, f32 intensity) {
    const f32 brightness = intensity * GetLuminance(color);
    if (brightness <= 0.0f) return intensity;
    const f32 wanted = Lerp(fromIntensity * GetLuminance(from), toIntensity * GetLuminance(to), blend);
    return wanted * intensity / brightness;
}

Float4 BlendColorLuminance(const Float4& previous, const Float4& next, f32 blend) {
    Float4 color = LerpColor(previous, next, nn::util::Clamp(blend, 0.0f, 1.0f));
    color.w = BlendIntensity(previous, previous.w, next, next.w, blend, color, color.w);
    return color;
}

Float4 BlendColorLog(const Float4& previous, const Float4& next, f32 blend) {
    const f32 from = nn::util::math::log(nn::util::math::fmax(previous.w, MinValue)) * Log2PerLog;
    const f32 to = nn::util::math::log(nn::util::math::fmax(next.w, MinValue)) * Log2PerLog;
    const f32 t = nn::util::Clamp(blend, 0.0f, 1.0f);
    Float4 color = LerpColor(previous, next, t);
    color.w = nn::util::math::exp2(BlendIntensity(previous, from, next, to, blend, color, Lerp(from, to, t)));
    return color;
}

}  // namespace

Float4 BlendEnvColors(EnvBlendType type, const Float4& previous, const Float4& next, f32 blend) {
    switch (type) {
    case EnvBlendType::Linear:
        return LerpColor(previous, next, nn::util::Clamp(blend, 0.0f, 1.0f));
    case EnvBlendType::Step:
        return blend <= 0.5f ? previous : next;
    case EnvBlendType::Luminance:
        return BlendColorLuminance(previous, next, blend);
    case EnvBlendType::Log:
        return BlendColorLog(previous, next, blend);
    case EnvBlendType::Power:
        break;
    }
    return next;
}

Float3 BlendEnvVectors(EnvBlendType type, const Float3& previous, const Float3& next, f32 blend) {
    if (type == EnvBlendType::Power) return next;
    return {BlendEnvValues(type, previous.x, next.x, blend), BlendEnvValues(type, previous.y, next.y, blend),
            BlendEnvValues(type, previous.z, next.z, blend)};
}

Float4 SceneEnvValues::GetColor(s32 index, u32 kind) {
    nn::os::LockMutex(&mutex);
    Float4 color = {0.5f, 0.5f, 0.5f, 1.0f};
    if (pBase != nullptr) {
        const EnvValueSource& from = pPrevious != nullptr ? *pPrevious : *pBase;
        const EnvValueSource& to = pNext != nullptr ? *pNext : *pBase;
        if (index == NextOnlyColor) {
            color = to.GetColor(index, kind);
        } else if (blend <= 0.0f) {
            color = from.GetColor(index, kind);
        } else if (blend >= 1.0f) {
            color = to.GetColor(index, kind);
        } else {
            const Float4 previous = from.GetColor(index, kind);
            const Float4 next = to.GetColor(index, kind);
            color = BlendEnvColors(GetEnvBlendType(index), previous, next, blend);
        }
    }
    nn::os::UnlockMutex(&mutex);
    return color;
}

Float3 SceneEnvValues::GetVector(s32 index, u32 kind) {
    nn::os::LockMutex(&mutex);
    Float3 vector{};
    if (pBase != nullptr) {
        const EnvValueSource& from = pPrevious != nullptr ? *pPrevious : *pBase;
        const EnvValueSource& to = pNext != nullptr ? *pNext : *pBase;
        if (blend <= 0.0f) {
            vector = from.GetVector(index, kind);
        } else if (blend >= 1.0f) {
            vector = to.GetVector(index, kind);
        } else {
            const Float3 previous = from.GetVector(index, kind);
            const Float3 next = to.GetVector(index, kind);
            vector = BlendEnvVectors(GetEnvBlendType(index), previous, next, blend);
        }
    }
    nn::os::UnlockMutex(&mutex);
    return vector;
}

bool SceneEnvValues::GetFlag(s32 index, u32 kind) {
    nn::os::LockMutex(&mutex);
    bool flag = false;
    if (pBase != nullptr) flag = (pNext != nullptr ? pNext : pBase)->GetFlag(index, kind);
    nn::os::UnlockMutex(&mutex);
    return flag;
}

Float4 EnvOverrideValues::GetColor(s32 index) const {
    const auto getFlagIndex = [index] {
        switch (index) {
        case Settings::CharaLightColor:
            return Settings::IsOverwriteCharaLight;
        case Settings::CharaLightSubColor:
            return Settings::IsOverwriteCharaLightSub;
        case Settings::AddSpecLightColor:
            return Settings::IsOverwriteAddSpecLightColor;
        case Settings::VignettingColor:
            return Settings::IsEnableOverwriteVignetting;
        case Settings::ParaFilterColor:
            return Settings::IsEnableParaFilter;
        default:
            return index;
        }
    };
    const s32 flagIndex = getFlagIndex();
    const bool hasNext = next.HasFlag(flagIndex);
    const bool hasPrevious = previous.HasFlag(flagIndex);
    if (!hasNext && !hasPrevious) return {1.0f, 1.0f, 1.0f, 1.0f};
    if (!hasNext) return previous.GetColor(index);
    if (!hasPrevious || blend >= 1.0f) return next.GetColor(index);
    if (blend <= 0.0f) return previous.GetColor(index);

    const Float4 from = previous.GetColor(index);
    const Float4 to = next.GetColor(index);
    return BlendEnvColors(GetEnvSettingsBlendType(index), from, to, blend);
}

Float3 EnvOverrideValues::GetVector(s32 index) const {
    bool hasNext = true;
    bool hasPrevious = true;
    switch (index) {
    case Settings::AddSpecLightDir:
        hasNext = next.HasFlag(Settings::IsOverwriteAddSpecLightDir);
        hasPrevious = previous.HasFlag(Settings::IsOverwriteAddSpecLightDir);
        break;
    case Settings::LocalDepthShadowDir:
        hasNext = next.HasFlag(Settings::IsLocalDepthShadow);
        hasPrevious = previous.HasFlag(Settings::IsLocalDepthShadow);
        break;
    case Settings::DemoLeavesShadowViewPos:
    case Settings::DemoLeavesShadowViewAt:
        break;
    default:
        return {};
    }
    if (!hasNext) return hasPrevious ? previous.GetVector(index) : Float3{};
    if (!hasPrevious || blend >= 1.0f) return next.GetVector(index);
    if (blend <= 0.0f) return previous.GetVector(index);

    const Float3 from = previous.GetVector(index);
    const Float3 to = next.GetVector(index);
    return BlendEnvVectors(GetEnvSettingsBlendType(index), from, to, blend);
}

Float4 CalcColorTemperature(f32 kelvin, f32 tint) {
    // Krystek's fit of the black body's path in (u, v)
    const f32 t = nn::util::Clamp(kelvin, 1000.0f, 15000.0f);
    const f32 t2 = t * t;
    const f32 pathU = (0.86011773f + 1.5411826e-4f * t + 1.2864122e-7f * t2) /
                      (1.0f + 8.4242021e-4f * t + 7.0814514e-7f * t2);
    const f32 pathV = (0.31739873f + 4.2280626e-5f * t + 4.2048168e-8f * t2) /
                      (1.0f - 2.8974182e-5f * t + 1.6145606e-7f * t2);

    // Its direction there; the tint goes across it
    f32 tangentU = (-1.1375812e9f - 1.9161562e6f * t - 1.53177f * t2) / nn::util::math::sqrt(1412139.9f + 1189.62f * t + t2);
    f32 tangentV = (1.9747154e9f - 705674.0f * t - 308.607f * t2) / nn::util::math::sqrt(6193636.0f - 179.456f * t + t2);
    const f32 length = nn::util::math::sqrt(tangentU * tangentU + tangentV * tangentV);
    if (length <= MinTangent) {
        tangentU = 0.0f;
        tangentV = 0.0f;
    } else {
        tangentU *= 1.0f / length;
        tangentV *= 1.0f / length;
    }
    const f32 u = pathU - tangentV * (tint * TintScale);
    const f32 v = pathV + tangentU * (tint * TintScale);

    const f32 denominator = 4.0f + 2.0f * u - 8.0f * v;
    if (nn::util::math::fabs(static_cast<f64>(denominator)) < MinDenominator) return {1.0f, 1.0f, 1.0f, 1.0f};
    const f32 x = 3.0f * u / denominator;
    const f32 y = 2.0f * v / denominator;

    // XYZ with Y = 1, then linear sRGB
    const f32 bigX = x / y;
    const f32 bigZ = (1.0f - (x + y)) / y;
    return {nn::util::math::fmax(3.2404542f * bigX - 1.5371385f - 0.4985314f * bigZ, 0.0f),
            nn::util::math::fmax(-0.969266f * bigX + 1.8760108f + 0.041556f * bigZ, 0.0f),
            nn::util::math::fmax(0.0556434f * bigX - 0.2040259f + 1.0572252f * bigZ, 0.0f), 1.0f};
}

void FillVolumeFogSet(EnvFogRecord* pSet, EnvWorldParams& world, u32 kind) {
    SceneEnvValues& values = world.values;
    pSet->enableProjectionShadow = values.GetFlag(Palette::FogEnableProjectionShadow, kind);
    pSet->enableHeightDecreasingDensity = 1;
    pSet->useHeightMap = values.GetFlag(Palette::FogUseHeightMap, kind);
    pSet->cutoffAtHeightMapMin = values.GetFlag(Palette::FogCutoffAtHeightMapMin, 0);   // (the same for both sets)
    pSet->heightAndNoise.x = values.Get(Palette::FogHeightFalloff, kind);
    pSet->heightAndNoise.y = values.Get(Palette::FogHeightYOffset, kind);
    pSet->heightAndNoise.z = values.Get(Palette::FogNoiseStrength, kind);
    pSet->nearDensity = values.Get(Palette::FogNearDensity, kind);
    pSet->nearFadeStart = values.Get(Palette::FogNearFadeStart, kind);
    pSet->nearFadeEnd = values.Get(Palette::FogNearFadeEnd, kind);
    pSet->farDensity = values.Get(Palette::FogFarDensity, kind);
    pSet->farFadeStart = values.Get(Palette::FogFarFadeStart, kind);
    pSet->farFadeEnd = values.Get(Palette::FogFarFadeEnd, kind);
    pSet->densityScale = values.Get(Palette::FogDensityScale, kind);
    pSet->colorDensity = values.Get(Palette::FogMieDensity, kind);
    pSet->color = values.GetColor(Palette::FogMieColor, kind);
    pSet->mieAnisotropy = values.Get(Palette::FogMieAnisotropy, kind);
    pSet->rayleighDensity = values.Get(Palette::FogRayleighDensity, kind);
    pSet->mulColorDensity = values.Get(Palette::FogAbsorptionDensity, kind);
    pSet->mulColor = values.GetColor(Palette::FogAbsorptionColor, kind);
    pSet->emissionDensity = values.Get(Palette::FogEmissionDensity, kind);
    pSet->emissionColor = values.GetColor(Palette::FogEmissionColor, kind);
}

}  // namespace gsys
