#include "nn/audio/audio_Voice.h"

#include <algorithm>
#include <cstdio>

#include "audio_Mixer.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"

namespace nn::audio {

namespace {

using detail::Destination;
using detail::GetMixer;
using detail::Mixer;
using detail::Voice;

/// change(mixer, voice) with the next update
template <typename F>
void ChangeVoice(const VoiceType* pVoice, F change) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.Find(pVoice);
    if (index < 0) return;
    mixer.Submit([index, change](Mixer& later) {
        if (Voice& voice = later.GetVoice(index); voice.isUsed) change(later, voice);
    });
}
/// read(voice), or 0 when there is none
template <typename F>
auto ReadVoice(const VoiceType* pVoice, F read) -> decltype(read(GetMixer().GetVoice(0))) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.Find(pVoice);
    return index >= 0 ? read(mixer.GetVoice(index)) : decltype(read(mixer.GetVoice(0))){};
}

template <typename Object>
bool SetDestination(const VoiceType* pVoice, const Object* pDestination, Destination::Kind kind) {
    int to;
    {
        const host::ScopedLock lock(GetMixer().mutex);
        to = GetMixer().Find(pDestination);
    }
    ChangeVoice(pVoice, [to, kind](Mixer& mixer, Voice& voice) {
        const bool isThere = to >= 0 && (kind == Destination::Kind::Mix ? mixer.GetMix(to).isUsed : mixer.GetSplitter(to).isUsed);
        voice.destination = isThere ? Destination{kind, to} : Destination{};
        voice.isNew = true;
    });
    return true;
}
void SetMixVolume(const VoiceType* pVoice, f32 volume, s32 channel, s32 buffer) {
    if (channel < 0 || channel >= detail::kMostChannels || buffer < 0 || buffer >= detail::kMostBuffers) return;
    ChangeVoice(pVoice, [volume, channel, buffer](Mixer&, Voice& voice) { voice.volumes.wanted[channel][buffer] = volume; });
}

/// audio.wb_dump: the first 40 buffers, each after the coefficients
void DumpBuffer(int voice, SampleFormat format, s32 sampleRate, const WaveBuffer& buffer) {
    constexpr int kMostFiles = 40;
    static int s_Count = 0;   // (the mixer's mutex is held)
    const char* pFolder = host::GetSettings().Get(ounce::setting::AUDIO_WB_DUMP);
    if (*pFolder == 0 || s_Count == kMostFiles) return;
    char path[512];
    std::snprintf(path, sizeof(path), "%s/wb%02d_v%d_f%d_r%d_s%d_e%d.bin", pFolder, s_Count++, voice, static_cast<int>(format), sampleRate, buffer.start, buffer.end);
    if (std::FILE* pFile = std::fopen(path, "wb")) {
        std::fwrite(buffer.pBuffer, 1, buffer.size, pFile);
        std::fclose(pFile);
    }
}

}  // namespace

bool AcquireVoiceSlot(AudioRendererConfig*, VoiceType* pVoice, s32 sampleRate, s32 channelCount, SampleFormat format, s32, const AdpcmParameter* pParameter,
                      u64 parameterSize, const VoiceType::BehaviorOptions*) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.AcquireVoice();
    if (index < 0) return false;
    Voice& voice = mixer.GetVoice(index);
    if (sampleRate > 0) voice.sampleRate = sampleRate;
    voice.channelCount = std::clamp(channelCount, 1, detail::kMostChannels);
    voice.format = format;
    voice.source.Reset(format, voice.channelCount, parameterSize >= sizeof(AdpcmParameter) ? pParameter : nullptr);
    pVoice->handle = {static_cast<u32>(index), static_cast<u32>(detail::ObjectTag::Voice)};
    if (host::GetSettings().Get(ounce::setting::LOG_AUDIO)) {
        host::Log("audio: voice %d: %d Hz, %d channels, format %d", index, voice.sampleRate, voice.channelCount, static_cast<int>(format));
    }
    return true;
}
void ReleaseVoiceSlot(AudioRendererConfig*, VoiceType* pVoice) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.Find(pVoice);
    if (index < 0) return;
    mixer.GetVoice(index).isReleased = true;
    mixer.Submit([index](Mixer& later) { later.GetVoice(index).isUsed = false; });
}
bool IsVoiceValid(const VoiceType* pVoice) {
    const host::ScopedLock lock(GetMixer().mutex);
    return GetMixer().Find(pVoice) >= 0;
}

bool SetVoiceDestination(AudioRendererConfig*, VoiceType* pVoice, SubMixType* pDestination) { return SetDestination(pVoice, pDestination, Destination::Kind::Mix); }
bool SetVoiceDestination(AudioRendererConfig*, VoiceType* pVoice, FinalMixType* pDestination) { return SetDestination(pVoice, pDestination, Destination::Kind::Mix); }
bool SetVoiceDestination(AudioRendererConfig*, VoiceType* pVoice, SplitterType* pDestination) { return SetDestination(pVoice, pDestination, Destination::Kind::Splitter); }
void ClearVoiceDestination(AudioRendererConfig*, VoiceType* pVoice) { SetDestination<SubMixType>(pVoice, nullptr, Destination::Kind::Mix); }
void SetVoiceMixVolume(VoiceType* pVoice, SubMixType*, f32 volume, s32 channel, s32 buffer) { SetMixVolume(pVoice, volume, channel, buffer); }
void SetVoiceMixVolume(VoiceType* pVoice, FinalMixType*, f32 volume, s32 channel, s32 buffer) { SetMixVolume(pVoice, volume, channel, buffer); }
void SetVoiceVolume(VoiceType* pVoice, f32 volume) {
    ChangeVoice(pVoice, [volume](Mixer&, Voice& voice) { voice.volume = volume; });
}
void SetVoicePitch(VoiceType* pVoice, f32 pitch) {
    ChangeVoice(pVoice, [pitch](Mixer&, Voice& voice) { voice.pitch = pitch; });
}
void SetVoiceBiquadFilterParameter(VoiceType* pVoice, s32 filter, const TBiquadFilterParameter<f32>& parameter) {
    if (filter < 0 || filter > 1) return;
    ChangeVoice(pVoice, [filter, parameter](Mixer&, Voice& voice) {
        Voice::Filter& changed = voice.filters[filter];
        if (parameter.isEnabled && !changed.isEnabled) changed = {};
        changed.isEnabled = parameter.isEnabled;
        std::copy(std::begin(parameter.numerator), std::end(parameter.numerator), changed.numerator);
        std::copy(std::begin(parameter.denominator), std::end(parameter.denominator), changed.denominator);
    });
}
void SetVoicePlayState(VoiceType* pVoice, VoiceType::PlayState state) {
    ChangeVoice(pVoice, [state](Mixer&, Voice& voice) { voice.SetState(state); });
}

bool AppendWaveBuffer(VoiceType* pVoice, const WaveBuffer* pBuffer) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.Find(pVoice);
    if (index < 0) return false;
    Voice& voice = mixer.GetVoice(index);
    if (voice.source.GetWaitingCount() + voice.appendedCount >= detail::VoiceSource::kMostWaiting) return false;
    DumpBuffer(index, voice.format, voice.sampleRate, *pBuffer);
    ++voice.appendedCount;
    mixer.Submit([index, pBuffer, buffer = *pBuffer](Mixer& later) {
        Voice& appended = later.GetVoice(index);
        if (!appended.isUsed) return;
        --appended.appendedCount;
        appended.source.Append(pBuffer, buffer);
    });
    return true;
}
const WaveBuffer* GetReleasedWaveBuffer(VoiceType* pVoice) {
    return ReadVoice(pVoice, [](Voice& voice) { return voice.source.TakeReleased(); });
}
s32 GetWaveBufferCount(const VoiceType* pVoice) {
    return ReadVoice(pVoice, [](Voice& voice) { return voice.source.GetCount() + voice.appendedCount; });
}
s64 GetVoicePlayedSampleCount(const VoiceType* pVoice) {
    return ReadVoice(pVoice, [](Voice& voice) { return voice.source.GetPlayedCount(); });
}

}  // namespace nn::audio
