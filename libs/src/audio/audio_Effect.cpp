#include "nn/audio/audio_Effect.h"

#include <algorithm>

#include "audio_Mixer.h"
#include "nn/audio/audio_I3dl2Reverb.h"

namespace nn::audio {

namespace {

using detail::GetMixer;
using detail::Mixer;
using detail::Reverb;

/// Samples of 32 bits, and a head
u64 GetBufferSize(s32 sampleCount, s32 channelCount) { return static_cast<u64>(sampleCount) * static_cast<u64>(channelCount) * 4 + 0x100; }

template <typename F>
void ChangeLimiter(F change) {
    const host::ScopedLock lock(GetMixer().mutex);
    change(GetMixer().GetLimiter());
}
template <typename F>
void ChangeReverb(const I3dl2ReverbType* pReverb, F change) {
    const host::ScopedLock lock(GetMixer().mutex);
    if (Reverb* pFound = GetMixer().FindReverb(pReverb)) change(*pFound);
}
template <typename T>
void Set(const I3dl2ReverbType* pReverb, T Reverb::Parameters::*pMember, T value) {
    ChangeReverb(pReverb, [&](Reverb& reverb) { reverb.parameters.*pMember = value; });
}
/// 0: there is none
template <typename T>
T Get(const I3dl2ReverbType* pReverb, T Reverb::Parameters::*pMember) {
    T value{};
    ChangeReverb(pReverb, [&](const Reverb& reverb) { value = reverb.parameters.*pMember; });
    return value;
}

template <typename MixObject>
u32 AddReverb(I3dl2ReverbType* pReverb, const MixObject* pMix, s32 channelCount) {
    constexpr u32 kRefused = 0x35299;   // (an error of the audio module)
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int mix = mixer.Find(pMix), index = mix >= 0 ? mixer.AddReverb(mix, channelCount) : -1;
    if (index < 0) return kRefused;
    pReverb->handle = {static_cast<u32>(index), static_cast<u32>(detail::ObjectTag::I3dl2Reverb)};
    return 0;
}
void RemoveReverb(I3dl2ReverbType* pReverb) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    if (mixer.FindReverb(pReverb)) mixer.RemoveReverb(static_cast<int>(pReverb->handle.index));
}

}  // namespace

u64 GetRequiredBufferSizeForAuxSendReturnBuffer(const AudioRendererParameter*, s32 sampleCount, s32 channelCount) { return GetBufferSize(sampleCount, channelCount); }
u64 GetRequiredBufferSizeForCapture(const AudioRendererParameter*, s32 sampleCount, s32 channelCount) { return GetBufferSize(sampleCount, channelCount); }
u64 GetRequiredBufferSizeForCircularBufferSink(const AudioRendererParameter*, s32 channelCount, s32 sampleCount, SampleFormat) { return GetBufferSize(sampleCount, channelCount); }
/// All were taken
s32 WriteAuxReturnBuffer(AuxType*, const s32*, s32 sampleCount) { return sampleCount; }
// (none: the effects are not applied)
void GetReverbInputOutput(const ReverbType*, s8*, s8*, s32* pOutCount, s32) { *pOutCount = 0; }
void GetCompressorInputOutput(const CompressorType*, s8*, s8*, s32* pOutCount, s32) { *pOutCount = 0; }
void GetLightLimiterInputOutput(const LightLimiterType*, s8*, s8*, s32* pOutCount, s32) { *pOutCount = 0; }

void SetLightLimiterInputGain(LightLimiterType*, f32 value) {
    ChangeLimiter([&](detail::Limiter& limiter) { limiter.inputGain = value; });
}
void SetLightLimiterOutputGain(LightLimiterType*, f32 value) {
    ChangeLimiter([&](detail::Limiter& limiter) { limiter.outputGain = value; });
}
void SetLightLimiterThreshold(LightLimiterType*, f32 value) {
    ChangeLimiter([&](detail::Limiter& limiter) { limiter.threshold = value; });
}
void SetLightLimiterEnabled(LightLimiterType*, bool isEnabled) {
    ChangeLimiter([&](detail::Limiter& limiter) { limiter.isEnabled = isEnabled; });
}
bool IsLightLimiterEnabled(const LightLimiterType*) {
    bool isEnabled = false;
    ChangeLimiter([&](const detail::Limiter& limiter) { isEnabled = limiter.isEnabled; });
    return isEnabled;
}

u32 AddI3dl2Reverb(AudioRendererConfig*, I3dl2ReverbType* pReverb, u8*, u64, SubMixType* pMix, s32 channelCount) { return AddReverb(pReverb, pMix, channelCount); }
u32 AddI3dl2Reverb(AudioRendererConfig*, I3dl2ReverbType* pReverb, u8*, u64, FinalMixType* pMix, s32 channelCount) { return AddReverb(pReverb, pMix, channelCount); }
void RemoveI3dl2Reverb(AudioRendererConfig*, I3dl2ReverbType* pReverb, SubMixType*) { RemoveReverb(pReverb); }
void RemoveI3dl2Reverb(AudioRendererConfig*, I3dl2ReverbType* pReverb, FinalMixType*) { RemoveReverb(pReverb); }
void SetI3dl2ReverbEnabled(I3dl2ReverbType* pReverb, bool isEnabled) {
    ChangeReverb(pReverb, [&](Reverb& reverb) { reverb.isEnabled = isEnabled; });
}
bool IsI3dl2ReverbEnabled(const I3dl2ReverbType* pReverb) {
    bool isEnabled = false;
    ChangeReverb(pReverb, [&](const Reverb& reverb) { isEnabled = reverb.isEnabled; });
    return isEnabled;
}
void SetI3dl2ReverbInputOutput(I3dl2ReverbType* pReverb, const s8* pInputs, const s8* pOutputs, s32 count) {
    ChangeReverb(pReverb, [&](Reverb& reverb) {
        reverb.channelCount = std::clamp(count, 0, detail::kMostChannels);
        std::copy_n(pInputs, reverb.channelCount, reverb.inputs);
        std::copy_n(pOutputs, reverb.channelCount, reverb.outputs);
    });
}
void GetI3dl2ReverbInputOutput(const I3dl2ReverbType* pReverb, s8* pInputs, s8* pOutputs, s32* pOutCount, s32 count) {
    s32 channelCount = 0;
    ChangeReverb(pReverb, [&](const Reverb& reverb) {
        channelCount = reverb.channelCount;
        std::copy_n(reverb.inputs, std::clamp(count, 0, channelCount), pInputs);
        std::copy_n(reverb.outputs, std::clamp(count, 0, channelCount), pOutputs);
    });
    if (pOutCount) *pOutCount = channelCount;
}

using Parameters = Reverb::Parameters;
void SetI3dl2ReverbRoomGain(I3dl2ReverbType* pReverb, f32 value) { Set(pReverb, &Parameters::room, value); }
f32 GetI3dl2ReverbRoomGain(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::room); }
void SetI3dl2ReverbRoomHfGain(I3dl2ReverbType* pReverb, f32 value) { Set(pReverb, &Parameters::roomHf, value); }
f32 GetI3dl2ReverbRoomHfGain(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::roomHf); }
void SetI3dl2ReverbReflectionsGain(I3dl2ReverbType* pReverb, f32 value) { Set(pReverb, &Parameters::reflections, value); }
f32 GetI3dl2ReverbReflectionsGain(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::reflections); }
void SetI3dl2ReverbReverbGain(I3dl2ReverbType* pReverb, f32 value) { Set(pReverb, &Parameters::reverb, value); }
f32 GetI3dl2ReverbReverbGain(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::reverb); }
void SetI3dl2ReverbLateReverbHfDecayRatio(I3dl2ReverbType* pReverb, f32 value) { Set(pReverb, &Parameters::hfDecayRatio, value); }
f32 GetI3dl2ReverbLateReverbHfDecayRatio(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::hfDecayRatio); }
void SetI3dl2ReverbLateReverbDiffusion(I3dl2ReverbType* pReverb, f32 value) { Set(pReverb, &Parameters::diffusion, value); }
f32 GetI3dl2ReverbLateReverbDiffusion(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::diffusion); }
void SetI3dl2ReverbLateReverbDensity(I3dl2ReverbType* pReverb, f32 value) { Set(pReverb, &Parameters::density, value); }
f32 GetI3dl2ReverbLateReverbDensity(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::density); }
void SetI3dl2ReverbHfReference(I3dl2ReverbType* pReverb, f32 value) { Set(pReverb, &Parameters::hfReference, value); }
f32 GetI3dl2ReverbHfReference(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::hfReference); }
void SetI3dl2ReverbDryGain(I3dl2ReverbType* pReverb, f32 value) { Set(pReverb, &Parameters::dry, value); }
f32 GetI3dl2ReverbDryGain(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::dry); }
void SetI3dl2ReverbLateReverbDecayTime(I3dl2ReverbType* pReverb, s64 time) { Set(pReverb, &Parameters::decayNs, time); }
s64 GetI3dl2ReverbLateReverbDecayTime(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::decayNs); }
void SetI3dl2ReverbReflectionDelayTime(I3dl2ReverbType* pReverb, s64 time) { Set(pReverb, &Parameters::reflectionDelayNs, time); }
s64 GetI3dl2ReverbReflectionDelayTime(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::reflectionDelayNs); }
void SetI3dl2ReverbLateReverbDelayTime(I3dl2ReverbType* pReverb, s64 time) { Set(pReverb, &Parameters::lateDelayNs, time); }
s64 GetI3dl2ReverbLateReverbDelayTime(const I3dl2ReverbType* pReverb) { return Get(pReverb, &Parameters::lateDelayNs); }

}  // namespace nn::audio
