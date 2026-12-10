
#include "gsys/gsys_Env.h"
#include "nn/util/util_Math.h"

// The fades of the lights, and the lights' values by the time of day

namespace gsys {

namespace {

constexpr s32 kDay = 24 * 60 * 60;

/// start + t (end - start), rounded once
f32 Lerp(f32 start, f32 end, f32 t) { return nn::util::math::fma(end - start, t, start); }

f32 Clamp01(f32 value) {
    const f32 top = value > 1.0f ? 1.0f : value;
    return value < 0.0f ? 0.0f : top;
}

nn::util::Float4 Lerp(const nn::util::Float4& start, const nn::util::Float4& end, f32 t) {
    return {Lerp(start.x, end.x, t), Lerp(start.y, end.y, t), Lerp(start.z, end.z, t), Lerp(start.w, end.w, t)};
}

s32 WrapDay(s32 time) {
    const s32 rest = time % kDay;
    return rest < 0 ? rest + kDay : rest;
}

}  // namespace

bool EnvLightFade::Update(f32 step) {
    time += step;
    const f32 ratio = duration > 0.0f ? time / duration : 1.0f;
    EnvFadeLight& light = *pLight;
    light.flags450 &= static_cast<u8>(~EnvFadeLight::Flag450_Unk1);
    light.intensity = Lerp(intensityStart, intensityEnd, ratio);
    light.color = Lerp(colorStart, colorEnd, Clamp01(ratio));
    const bool isOffAtOne = light.kind == EnvFadeLight::Kind_OffAtOne;
    if (isOffAtOne || static_cast<u32>(light.kind) <= static_cast<u32>(EnvFadeLight::Kind_LastOffAtZero)) {
        const bool isOn = light.intensity != (isOffAtOne ? 1.0f : 0.0f);
        if (isOn != (light.isEnabled != 0)) {
            light.isEnabled = isOn ? 1 : 0;
            light.pSet->state |= EnvObjectSet::State_ListChanged;
        }
    }
    return time < duration;
}

bool EnvSceneLightFade::Update(f32 step) {
    constexpr nn::util::Float3 kLuminance = {0.298912f, 0.586611f, 0.114478f};
    constexpr f32 kMinUnk2c = 0.001f;
    time += step;
    const f32 ratio = time / duration;
    EnvSceneLight& light = *pLight;
    if (light.GetKind() == EnvSceneLight::Kind_Rate) {
        light.GetRate() = Lerp(rateStart, rateEnd, ratio);
        return time < duration;
    }
    if (hasColor == 1) {
        const nn::util::Float4 color = Lerp(colorStart, colorEnd, Clamp01(ratio));
        f32 luminance = color.x * kLuminance.x;
        luminance = nn::util::math::fma(color.y, kLuminance.y, luminance);
        luminance = nn::util::math::fma(color.z, kLuminance.z, luminance);
        if (luminance > 0.0f) {
            const f32 scale = 1.0f / luminance;
            light.color = {color.x * scale, color.y * scale, color.z * scale, color.w};
        } else {
            light.color = {0.0f, 0.0f, 0.0f, color.w};
        }
    }
    if (hasUnk28 == 1) {
        const f32 value = Lerp(unk28Start, unk28End, ratio);
        light.unk28 = value < 0.0f ? 0.0f : value;
    }
    if (hasUnk2c == 1) {
        const f32 value = Lerp(unk2cStart, unk2cEnd, ratio);
        light.unk2c = value < kMinUnk2c ? kMinUnk2c : value;
    }
    return time < duration;
}

void LightTimeTable::Update(s32 time) {
    const s32 now = WrapDay(time);
    for (s32 i = 0; i < entries.size(); ++i) {
        const LightTimeEntry& entry = *entries[i];
        const s32 past = now - WrapDay(entry.start);
        const s32 elapsed = past < 0 ? past + kDay : past;
        if (elapsed >= entry.length) continue;
        const f32 t = Clamp01(static_cast<f32>(elapsed) / static_cast<f32>(entry.length));
        const LightTimeParam& start = *entry.pParam;
        const LightTimeParam& end = *entry.pNext->pParam;
        color = Lerp(start.Get(&LightTimeParam::color, &LightTimeParam::ownColor),
                     end.Get(&LightTimeParam::color, &LightTimeParam::ownColor), t);
        strength = Lerp(start.Get(&LightTimeParam::strength, &LightTimeParam::ownStrength),
                        end.Get(&LightTimeParam::strength, &LightTimeParam::ownStrength), t);
        return;
    }
    color = {0.0f, 0.0f, 0.0f, 1.0f};
    strength = 0.0f;
}

void EnvBa0::UpdateLightTimeTables(s32 time) {
    nn::os::LockMutex(&lightTimeMutex);
    for (s32 i = 0; i < lightTimeTables.size(); ++i) lightTimeTables[i]->Update(time);
    nn::os::UnlockMutex(&lightTimeMutex);
}

/// Every fade once: those that are not over go back into their ring
template <typename Fade>
static void UpdateFades(PointerRing<Fade>& ring, f32 step) {
    constexpr s32 kMaxKept = 0x40;
    if (ring.readPosition == ring.writePosition) return;
    Fade* pKept[kMaxKept];
    s32 keptCount = 0;
    while (Fade* pFade = ring.TakeOldest()) {
        if (pFade->Update(step) && keptCount < kMaxKept) pKept[keptCount++] = pFade;
    }
    for (s32 i = 0; i < keptCount; ++i) ring.Push(pKept[i]);
}

void EnvBa0::UpdateLightFades(f32 step) { UpdateFades(lightFades, step); }
void EnvBa0::UpdateSceneLightFades(f32 step) { UpdateFades(sceneLightFades, step); }

}  // namespace gsys
