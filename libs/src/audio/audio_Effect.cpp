#include "nn/audio/audio_Effect.h"

#include <algorithm>
#include <memory>
#include <type_traits>
#include <utility>

#include "audio_AuxEffect.h"
#include "audio_BiquadEffect.h"
#include "audio_DelayEffect.h"
#include "audio_FixedPoint.h"
#include "audio_I3dl2Effect.h"
#include "audio_Mixer.h"
#include "audio_ReverbEffect.h"
#include "host/host_Log.h"
#include "nn/audio/audio_I3dl2Reverb.h"
#include "nn/util/util_BitUtil.h"

namespace nn::audio {

namespace {

using detail::GetMixer;
using detail::Mixer;
using detail::AuxEffect;
using detail::BiquadEffect;
using detail::DelayEffect;
using detail::I3dl2ReverbEffect;
using detail::Limiter;
using detail::MixEffect;
using detail::ReverbEffect;
namespace q14 = detail::q14;

constexpr s64 kNsPerMs = 1000000;

/// Samples of 32 bits, and a head
u64 GetBufferSize(s32 sampleCount, s32 channelCount) { return static_cast<u64>(sampleCount) * static_cast<u64>(channelCount) * 4 + 0x100; }

template <typename T>
void SetLimiter(T Limiter::Parameters::*pMember, T value) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    mixer.askedLimiter.*pMember = value;
    mixer.Submit([parameters = mixer.askedLimiter](Mixer& later) { later.GetLimiter().parameters = parameters; });
}

/// The mutex is held
template <typename Effect>
Effect& GetEffect(const detail::ObjectHandle& handle) {
    Effect* pFound = GetMixer().FindEffect<Effect>(handle);
    if (!pFound) Mixer::StopUnknown(handle);
    return *pFound;
}
/// ask(effect) at once, for the game to read back: it returns the change(effect) that comes with the next update
template <typename Effect, typename Object, typename F>
void ChangeEffect(const Object* pObject, F ask) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    mixer.SubmitEffect<Effect>(pObject->handle, ask(GetEffect<Effect>(pObject->handle)));
}
template <typename Effect, typename Object, typename F>
auto ReadEffect(const Object* pObject, F read) {
    const host::ScopedLock lock(GetMixer().mutex);
    return read(GetEffect<Effect>(pObject->handle));
}
/// make(mix's index, its buffers' count): the effect. It is made without the lock, which the renderer waits for: it may be megabytes
template <typename Object, typename MixObject, typename F>
u32 AddEffect(Object* pObject, const MixObject* pMix, F make) {
    constexpr u32 kNoRoom = 0xA99;   // (the SDK's)
    Mixer& mixer = GetMixer();
    int mix, bufferCount;
    {
        const host::ScopedLock lock(mixer.mutex);
        mix = mixer.GetIndex(pMix);
        bufferCount = static_cast<int>(mixer.GetMix(mix).buffers.size());
    }
    std::unique_ptr<MixEffect> pEffect = make(mix, bufferCount);
    const host::ScopedLock lock(mixer.mutex);
    return mixer.AddEffect(&pObject->handle, std::move(pEffect)) ? 0 : kNoRoom;
}
template <typename Object>
void RemoveEffect(Object* pObject) {
    const host::ScopedLock lock(GetMixer().mutex);
    GetMixer().RemoveEffect(&pObject->handle);
}

// What all of them have
template <typename Effect, typename Object>
void SetEnabled(const Object* pObject, bool isEnabled) {
    ChangeEffect<Effect>(pObject, [isEnabled](Effect& asked) {
        asked.asked.isEnabled = isEnabled;
        if constexpr (std::is_same_v<Effect, AuxEffect>) asked.RewindGame();
        return [isEnabled](Effect& effect) { effect.SetEnabled(isEnabled); };
    });
}
template <typename Effect, typename Object>
bool IsEnabled(const Object* pObject) {
    return ReadEffect<Effect>(pObject, [](const Effect& effect) { return effect.asked.isEnabled; });
}
/// (of one that was removed: false, as the SDK's)
template <typename Effect, typename Object>
bool IsRemovable(const Object* pObject) {
    const host::ScopedLock lock(GetMixer().mutex);
    const Effect* pFound = GetMixer().FindEffect<Effect>(pObject->handle);
    return pFound && pFound->IsRemovable();
}
template <typename Effect, typename Object>
void SetInputOutput(const Object* pObject, const s8* pInputs, const s8* pOutputs, s32 count) {
    ChangeEffect<Effect>(pObject, [&](Effect& asked) {
        asked.asked.channels = asked.MakeChannels(pInputs, pOutputs, count);
        if constexpr (std::is_same_v<Effect, AuxEffect>) asked.SetGameChannels(asked.asked.channels.count);
        return [channels = asked.asked.channels](Effect& effect) { effect.SetChannels(channels); };
    });
}
template <typename Effect, typename Object>
void GetInputOutput(const Object* pObject, s8* pInputs, s8* pOutputs, s32* pOutCount, s32 count) {
    const MixEffect::Channels channels = ReadEffect<Effect>(pObject, [](const Effect& effect) { return effect.asked.channels; });
    const s32 given = std::min(count, channels.count);
    std::copy_n(channels.inputs, given, pInputs);
    std::copy_n(channels.outputs, given, pOutputs);
    if (pOutCount) *pOutCount = given;
}
template <typename Effect, typename Object, typename T>
void SetParameter(const Object* pObject, T Effect::Parameters::*pMember, T value) {
    ChangeEffect<Effect>(pObject, [&](Effect& asked) {
        asked.askedParameters.*pMember = value;
        return [parameters = asked.askedParameters](Effect& effect) { effect.SetParameters(parameters); };
    });
}

template <typename MixObject>
u32 AddAuxTo(AuxType* pAux, const MixObject* pMix, u64 size) {
    constexpr u64 kHeadSize = 0x80;
    const s32 sampleCount = size > kHeadSize ? static_cast<s32>(std::min<u64>((size - kHeadSize) / sizeof(s32), 1u << 24)) : 0;
    return AddEffect(pAux, pMix, [&](int mix, int bufferCount) { return std::make_unique<AuxEffect>(mix, bufferCount, sampleCount); });
}
template <typename MixObject>
u32 AddDelayTo(DelayType* pDelay, const MixObject* pMix, s64 time, s32 channelCount) {
    return AddEffect(pDelay, pMix, [&](int mix, int) { return std::make_unique<DelayEffect>(mix, channelCount, time / kNsPerMs); });
}
template <typename MixObject>
u32 AddReverbTo(ReverbType* pReverb, const MixObject* pMix, s32 channelCount) {
    return AddEffect(pReverb, pMix, [&](int mix, int) { return std::make_unique<ReverbEffect>(mix, channelCount); });
}
template <typename MixObject>
u32 AddBiquadFilterTo(BiquadFilterType* pBiquadFilter, const MixObject* pMix) {
    return AddEffect(pBiquadFilter, pMix, [](int mix, int) { return std::make_unique<BiquadEffect>(mix); });
}
template <typename MixObject>
u32 AddI3dl2ReverbTo(I3dl2ReverbType* pReverb, const MixObject* pMix, s32 channelCount) {
    return AddEffect(pReverb, pMix, [&](int mix, int) { return std::make_unique<I3dl2ReverbEffect>(mix, channelCount); });
}

void Set(const DelayType* pDelay, s32 DelayEffect::Parameters::*pMember, f32 value) {
    SetParameter<DelayEffect>(pDelay, pMember, q14::FromFloat(value));
}
template <typename T>
void Set(const ReverbType* pReverb, T ReverbEffect::Parameters::*pMember, T value) {
    SetParameter<ReverbEffect>(pReverb, pMember, value);
}
int CheckMode(int mode, int count) {
    if (mode < 0 || mode >= count) host::Fatal("nn::audio: a reverb's mode %d, of %d", mode, count);
    return mode;
}
template <typename T>
void Set(const I3dl2ReverbType* pReverb, T I3dl2ReverbEffect::Parameters::*pMember, T value) {
    SetParameter<I3dl2ReverbEffect>(pReverb, pMember, value);
}
/// Whole microseconds, as the SDK keeps them
f32 ToSeconds(s64 time) { return static_cast<f32>(time / 1000) / 1e6f; }
s64 ToTime(f32 seconds) { return static_cast<s64>(seconds * 1e6f) * 1000; }
template <typename T>
T Get(const I3dl2ReverbType* pReverb, T I3dl2ReverbEffect::Parameters::*pMember) {
    return ReadEffect<I3dl2ReverbEffect>(pReverb, [&](const I3dl2ReverbEffect& reverb) -> T { return reverb.askedParameters.*pMember; });
}

}  // namespace

u64 GetRequiredBufferSizeForAuxSendReturnBuffer(const AudioRendererParameter* pParameter, s32 frameCount, s32 channelCount) {
    return util::AlignUp(static_cast<u64>(static_cast<s64>(channelCount) * frameCount * pParameter->sampleCount) * sizeof(s32), 0x40) + 0x80;
}
u64 GetRequiredBufferSizeForCapture(const AudioRendererParameter*, s32 sampleCount, s32 channelCount) { return GetBufferSize(sampleCount, channelCount); }
u64 GetRequiredBufferSizeForCircularBufferSink(const AudioRendererParameter*, s32 channelCount, s32 sampleCount, SampleFormat) { return GetBufferSize(sampleCount, channelCount); }
// (none: the effects are not applied)
void GetCompressorInputOutput(const CompressorType*, s8*, s8*, s32* pOutCount, s32) { *pOutCount = 0; }
void GetLightLimiterInputOutput(const LightLimiterType*, s8*, s8*, s32* pOutCount, s32) { *pOutCount = 0; }

void SetLightLimiterInputGain(LightLimiterType*, f32 value) {
    SetLimiter(&Limiter::Parameters::inputGain, value);
}
void SetLightLimiterOutputGain(LightLimiterType*, f32 value) {
    SetLimiter(&Limiter::Parameters::outputGain, value);
}
void SetLightLimiterThreshold(LightLimiterType*, f32 value) {
    SetLimiter(&Limiter::Parameters::threshold, value);
}
void SetLightLimiterEnabled(LightLimiterType*, bool isEnabled) {
    SetLimiter(&Limiter::Parameters::isEnabled, isEnabled);
}
bool IsLightLimiterEnabled(const LightLimiterType*) {
    const host::ScopedLock lock(GetMixer().mutex);
    return GetMixer().askedLimiter.isEnabled;
}

u32 AddAux(AudioRendererConfig*, AuxType* pAux, SubMixType* pMix, u8*, u8*, u64 size) { return AddAuxTo(pAux, pMix, size); }
u32 AddAux(AudioRendererConfig*, AuxType* pAux, FinalMixType* pMix, u8*, u8*, u64 size) { return AddAuxTo(pAux, pMix, size); }
void RemoveAux(AudioRendererConfig*, AuxType* pAux, SubMixType*) { RemoveEffect(pAux); }
void RemoveAux(AudioRendererConfig*, AuxType* pAux, FinalMixType*) { RemoveEffect(pAux); }
void SetAuxEnabled(AuxType* pAux, bool isEnabled) { SetEnabled<AuxEffect>(pAux, isEnabled); }
bool IsAuxEnabled(const AuxType* pAux) { return IsEnabled<AuxEffect>(pAux); }
void SetAuxInputOutput(AuxType* pAux, const s8* pInputs, const s8* pOutputs, s32 count) { SetInputOutput<AuxEffect>(pAux, pInputs, pOutputs, count); }
bool IsAuxRemovable(const AuxType* pAux) { return IsRemovable<AuxEffect>(pAux); }
s32 GetAuxSampleCount(const AuxType* pAux) {
    return ReadEffect<AuxEffect>(pAux, [](const AuxEffect& aux) -> s32 { return aux.GetSampleCount(); });
}
s32 ReadAuxSendBuffer(AuxType* pAux, s32* pSamples, s32 sampleCount) {
    return ReadEffect<AuxEffect>(pAux, [&](AuxEffect& aux) -> s32 { return aux.ReadSend({pSamples, static_cast<size_t>(std::max(sampleCount, 0))}); });
}
s32 WriteAuxReturnBuffer(AuxType* pAux, const s32* pSamples, s32 sampleCount) {
    return ReadEffect<AuxEffect>(pAux, [&](AuxEffect& aux) -> s32 { return aux.WriteReturn({pSamples, static_cast<size_t>(std::max(sampleCount, 0))}); });
}

u32 AddDelay(AudioRendererConfig*, DelayType* pDelay, u8*, u64, SubMixType* pMix, s64 time, s32 channelCount) { return AddDelayTo(pDelay, pMix, time, channelCount); }
u32 AddDelay(AudioRendererConfig*, DelayType* pDelay, u8*, u64, FinalMixType* pMix, s64 time, s32 channelCount) { return AddDelayTo(pDelay, pMix, time, channelCount); }
void RemoveDelay(AudioRendererConfig*, DelayType* pDelay, SubMixType*) { RemoveEffect(pDelay); }
void RemoveDelay(AudioRendererConfig*, DelayType* pDelay, FinalMixType*) { RemoveEffect(pDelay); }
void SetDelayEnabled(DelayType* pDelay, bool isEnabled) { SetEnabled<DelayEffect>(pDelay, isEnabled); }
bool IsDelayEnabled(const DelayType* pDelay) { return IsEnabled<DelayEffect>(pDelay); }
void SetDelayInputOutput(DelayType* pDelay, const s8* pInputs, const s8* pOutputs, s32 count) { SetInputOutput<DelayEffect>(pDelay, pInputs, pOutputs, count); }
bool IsDelayRemovable(const DelayType* pDelay) { return IsRemovable<DelayEffect>(pDelay); }
void SetDelayTime(DelayType* pDelay, s64 time) {
    ChangeEffect<DelayEffect>(pDelay, [ms = time / kNsPerMs](DelayEffect& asked) {
        asked.askedTime = ms;
        return [ms](DelayEffect& delay) { delay.SetTime(ms); };
    });
}
s64 GetDelayTime(const DelayType* pDelay) {
    return ReadEffect<DelayEffect>(pDelay, [](const DelayEffect& delay) { return delay.askedTime * kNsPerMs; });
}
void SetDelayInGain(DelayType* pDelay, f32 value) { Set(pDelay, &DelayEffect::Parameters::in, value); }
void SetDelayFeedbackGain(DelayType* pDelay, f32 value) { Set(pDelay, &DelayEffect::Parameters::feedback, value); }
void SetDelayDryGain(DelayType* pDelay, f32 value) { Set(pDelay, &DelayEffect::Parameters::dry, value); }
void SetDelayChannelSpread(DelayType* pDelay, f32 value) { Set(pDelay, &DelayEffect::Parameters::channelSpread, value); }
void SetDelayLowPassAmount(DelayType* pDelay, f32 value) { Set(pDelay, &DelayEffect::Parameters::lowPass, value); }

u32 AddReverb(AudioRendererConfig*, ReverbType* pReverb, u8*, u64, SubMixType* pMix, s32 channelCount) { return AddReverbTo(pReverb, pMix, channelCount); }
u32 AddReverb(AudioRendererConfig*, ReverbType* pReverb, u8*, u64, FinalMixType* pMix, s32 channelCount) { return AddReverbTo(pReverb, pMix, channelCount); }
void RemoveReverb(AudioRendererConfig*, ReverbType* pReverb, SubMixType*) { RemoveEffect(pReverb); }
void RemoveReverb(AudioRendererConfig*, ReverbType* pReverb, FinalMixType*) { RemoveEffect(pReverb); }
void SetReverbEnabled(ReverbType* pReverb, bool isEnabled) { SetEnabled<ReverbEffect>(pReverb, isEnabled); }
bool IsReverbEnabled(const ReverbType* pReverb) { return IsEnabled<ReverbEffect>(pReverb); }
void SetReverbInputOutput(ReverbType* pReverb, const s8* pInputs, const s8* pOutputs, s32 count) { SetInputOutput<ReverbEffect>(pReverb, pInputs, pOutputs, count); }
bool IsReverbRemovable(const ReverbType* pReverb) { return IsRemovable<ReverbEffect>(pReverb); }
void GetReverbInputOutput(const ReverbType* pReverb, s8* pInputs, s8* pOutputs, s32* pOutCount, s32 count) {
    GetInputOutput<ReverbEffect>(pReverb, pInputs, pOutputs, pOutCount, count);
}
void SetReverbEarlyMode(ReverbType* pReverb, ReverbType::EarlyMode mode) {
    Set(pReverb, &ReverbEffect::Parameters::earlyMode, CheckMode(static_cast<int>(mode), ReverbEffect::kEarlyModes));
}
void SetReverbLateMode(ReverbType* pReverb, ReverbType::LateMode mode) {
    Set(pReverb, &ReverbEffect::Parameters::lateMode, CheckMode(static_cast<int>(mode), ReverbEffect::kLateModes));
}
void SetReverbPredelayTime(ReverbType* pReverb, s64 time) {
    Set(pReverb, &ReverbEffect::Parameters::predelay, q14::FromFloat(static_cast<f32>(static_cast<s32>(time / 1000)) / 1000.0f));
}
void SetReverbDecayTime(ReverbType* pReverb, s64 time) {
    Set(pReverb, &ReverbEffect::Parameters::decay, q14::FromFloat(static_cast<f32>(static_cast<s32>(time / kNsPerMs)) / 1000.0f));
}
void SetReverbEarlyGain(ReverbType* pReverb, f32 value) { Set(pReverb, &ReverbEffect::Parameters::early, q14::FromFloat(value)); }
void SetReverbLateGain(ReverbType* pReverb, f32 value) { Set(pReverb, &ReverbEffect::Parameters::late, q14::FromFloat(value)); }
void SetReverbReverbGain(ReverbType* pReverb, f32 value) { Set(pReverb, &ReverbEffect::Parameters::reverb, q14::FromFloat(value)); }
void SetReverbOutGain(ReverbType* pReverb, f32 value) { Set(pReverb, &ReverbEffect::Parameters::out, q14::FromFloat(value)); }
void SetReverbDryGain(ReverbType* pReverb, f32 value) { Set(pReverb, &ReverbEffect::Parameters::dry, q14::FromFloat(value)); }
void SetReverbColoration(ReverbType* pReverb, f32 value) { Set(pReverb, &ReverbEffect::Parameters::coloration, q14::FromFloat(value)); }
void SetReverbHighFrequencyDecayRatio(ReverbType* pReverb, f32 value) { Set(pReverb, &ReverbEffect::Parameters::hfDecayRatio, q14::FromFloat(value)); }

u32 AddBiquadFilter(AudioRendererConfig*, BiquadFilterType* pBiquadFilter, SubMixType* pMix) { return AddBiquadFilterTo(pBiquadFilter, pMix); }
u32 AddBiquadFilter(AudioRendererConfig*, BiquadFilterType* pBiquadFilter, FinalMixType* pMix) { return AddBiquadFilterTo(pBiquadFilter, pMix); }
void RemoveBiquadFilter(AudioRendererConfig*, BiquadFilterType* pBiquadFilter, SubMixType*) { RemoveEffect(pBiquadFilter); }
void RemoveBiquadFilter(AudioRendererConfig*, BiquadFilterType* pBiquadFilter, FinalMixType*) { RemoveEffect(pBiquadFilter); }
void SetBiquadFilterEnabled(BiquadFilterType* pBiquadFilter, bool isEnabled) { SetEnabled<BiquadEffect>(pBiquadFilter, isEnabled); }
bool IsBiquadFilterEnabled(const BiquadFilterType* pBiquadFilter) { return IsEnabled<BiquadEffect>(pBiquadFilter); }
void SetBiquadFilterInputOutput(BiquadFilterType* pBiquadFilter, const s8* pInputs, const s8* pOutputs, s32 count) { SetInputOutput<BiquadEffect>(pBiquadFilter, pInputs, pOutputs, count); }
bool IsBiquadFilterRemovable(const BiquadFilterType* pBiquadFilter) { return IsRemovable<BiquadEffect>(pBiquadFilter); }
void SetBiquadFilterParameter(BiquadFilterType* pBiquadFilter, const TBiquadFilterParameter<f32>& parameter) {
    ChangeEffect<BiquadEffect>(pBiquadFilter, [&](BiquadEffect& asked) {
        asked.asked.isEnabled = parameter.isEnabled;
        return [parameter](BiquadEffect& filter) { filter.SetParameter(parameter); };
    });
}

u32 AddI3dl2Reverb(AudioRendererConfig*, I3dl2ReverbType* pReverb, u8*, u64, SubMixType* pMix, s32 channelCount) { return AddI3dl2ReverbTo(pReverb, pMix, channelCount); }
u32 AddI3dl2Reverb(AudioRendererConfig*, I3dl2ReverbType* pReverb, u8*, u64, FinalMixType* pMix, s32 channelCount) { return AddI3dl2ReverbTo(pReverb, pMix, channelCount); }
void RemoveI3dl2Reverb(AudioRendererConfig*, I3dl2ReverbType* pReverb, SubMixType*) { RemoveEffect(pReverb); }
void RemoveI3dl2Reverb(AudioRendererConfig*, I3dl2ReverbType* pReverb, FinalMixType*) { RemoveEffect(pReverb); }
void SetI3dl2ReverbEnabled(I3dl2ReverbType* pReverb, bool isEnabled) { SetEnabled<I3dl2ReverbEffect>(pReverb, isEnabled); }
bool IsI3dl2ReverbEnabled(const I3dl2ReverbType* pReverb) { return IsEnabled<I3dl2ReverbEffect>(pReverb); }
void SetI3dl2ReverbInputOutput(I3dl2ReverbType* pReverb, const s8* pInputs, const s8* pOutputs, s32 count) { SetInputOutput<I3dl2ReverbEffect>(pReverb, pInputs, pOutputs, count); }
bool IsI3dl2ReverbRemovable(const I3dl2ReverbType* pReverb) { return IsRemovable<I3dl2ReverbEffect>(pReverb); }
void GetI3dl2ReverbInputOutput(const I3dl2ReverbType* pReverb, s8* pInputs, s8* pOutputs, s32* pOutCount, s32 count) {
    GetInputOutput<I3dl2ReverbEffect>(pReverb, pInputs, pOutputs, pOutCount, count);
}

using Parameters = I3dl2ReverbEffect::Parameters;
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
void SetI3dl2ReverbLateReverbDecayTime(I3dl2ReverbType* pReverb, s64 time) { Set(pReverb, &Parameters::decay, ToSeconds(time)); }
s64 GetI3dl2ReverbLateReverbDecayTime(const I3dl2ReverbType* pReverb) { return ToTime(Get(pReverb, &Parameters::decay)); }
void SetI3dl2ReverbReflectionDelayTime(I3dl2ReverbType* pReverb, s64 time) { Set(pReverb, &Parameters::reflectionDelay, ToSeconds(time)); }
s64 GetI3dl2ReverbReflectionDelayTime(const I3dl2ReverbType* pReverb) { return ToTime(Get(pReverb, &Parameters::reflectionDelay)); }
void SetI3dl2ReverbLateReverbDelayTime(I3dl2ReverbType* pReverb, s64 time) { Set(pReverb, &Parameters::lateDelay, ToSeconds(time)); }
s64 GetI3dl2ReverbLateReverbDelayTime(const I3dl2ReverbType* pReverb) { return ToTime(Get(pReverb, &Parameters::lateDelay)); }

}  // namespace nn::audio
