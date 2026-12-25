#include "nn/audio/audio_Voice.h"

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

/// change(voice) with the next update
template <typename F>
void ChangeVoice(const VoiceType* pVoice, F change) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.GetIndex(pVoice);
    mixer.Submit([index, change](Mixer& later) { change(later.GetVoice(index)); });
}
template <typename F>
auto ReadVoice(const VoiceType* pVoice, F read) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    return read(mixer.GetVoice(mixer.GetIndex(pVoice)));
}

void ChangeDestination(const VoiceType* pVoice, const Destination& destination) {
    ChangeVoice(pVoice, [destination](Voice& voice) { voice.destination = destination, voice.isNew = true; });
}
template <typename Object>
bool SetDestination(const VoiceType* pVoice, const Object* pDestination, Destination::Kind kind) {
    int to;
    {
        const host::ScopedLock lock(GetMixer().mutex);
        to = GetMixer().GetIndex(pDestination);
    }
    ChangeDestination(pVoice, {kind, to});
    return true;
}
void SetMixVolume(const VoiceType* pVoice, f32 volume, s32 channel, s32 buffer) {
    ChangeVoice(pVoice, [volume, channel, buffer](Voice& voice) { voice.volumes.wanted[channel][buffer] = volume; });
}

/// audio.wb_dump: the first 40 buffers, each after the coefficients
void DumpBuffer(int voice, SampleFormat format, s32 sampleRate, const WaveBuffer& buffer) {
    constexpr int kMostFiles = 40;
    static int s_Count = 0;   // (the mixer's mutex is held)
    const char* pFolder = host::GetSettings().Get(ounce::setting::AUDIO_WB_DUMP);
    if (*pFolder == 0 || s_Count == kMostFiles) return;
    char path[512];
    std::snprintf(path, sizeof(path), "%s/wb%02d_v%d_f%d_r%d_s%d_e%d.bin", pFolder, s_Count++, voice, static_cast<int>(format), sampleRate, buffer.start, buffer.end);
    std::FILE* pFile = std::fopen(path, "wb");
    if (!pFile) host::Fatal("audio.wb_dump: %s cannot be written", path);
    std::fwrite(buffer.pBuffer, 1, buffer.size, pFile);
    std::fclose(pFile);
}

}  // namespace

bool AcquireVoiceSlot(AudioRendererConfig*, VoiceType* pVoice, s32 sampleRate, s32 channelCount, SampleFormat format, s32, const AdpcmParameter* pParameter,
                      u64 parameterSize, const VoiceType::BehaviorOptions*) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.AcquireVoice();
    if (index < 0) return false;
    Voice& voice = mixer.GetVoice(index);
    voice.sampleRate = sampleRate;
    voice.channelCount = channelCount;
    voice.format = format;
    voice.source.Reset(format, voice.channelCount, parameterSize >= sizeof(AdpcmParameter) ? pParameter : nullptr);
    pVoice->handle = {static_cast<u32>(index), static_cast<u32>(detail::ObjectTag::Voice)};
    if (host::GetSettings().Get(ounce::setting::LOG_AUDIO)) {
        host::Log("audio: voice %d: %d Hz, %d channels, format %d", index, voice.sampleRate, voice.channelCount, static_cast<int>(format));
    }
    return true;
}
void ReleaseVoiceSlot(AudioRendererConfig*, VoiceType* pVoice) {
    if (pVoice->handle.tag == 0) return;
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.GetIndex(pVoice);
    mixer.GetVoice(index).isReleased = true;
    mixer.Submit([index](Mixer& later) { later.GetVoice(index).isUsed = false; });
    pVoice->handle = {};
}
bool IsVoiceValid(const VoiceType* pVoice) {
    const host::ScopedLock lock(GetMixer().mutex);
    return GetMixer().Find(pVoice) >= 0;
}

bool SetVoiceDestination(AudioRendererConfig*, VoiceType* pVoice, SubMixType* pDestination) { return SetDestination(pVoice, pDestination, Destination::Kind::Mix); }
bool SetVoiceDestination(AudioRendererConfig*, VoiceType* pVoice, FinalMixType* pDestination) { return SetDestination(pVoice, pDestination, Destination::Kind::Mix); }
bool SetVoiceDestination(AudioRendererConfig*, VoiceType* pVoice, SplitterType* pDestination) { return SetDestination(pVoice, pDestination, Destination::Kind::Splitter); }
void ClearVoiceDestination(AudioRendererConfig*, VoiceType* pVoice) { ChangeDestination(pVoice, {}); }
void SetVoiceMixVolume(VoiceType* pVoice, SubMixType*, f32 volume, s32 channel, s32 buffer) { SetMixVolume(pVoice, volume, channel, buffer); }
void SetVoiceMixVolume(VoiceType* pVoice, FinalMixType*, f32 volume, s32 channel, s32 buffer) { SetMixVolume(pVoice, volume, channel, buffer); }
void SetVoiceVolume(VoiceType* pVoice, f32 volume) {
    ChangeVoice(pVoice, [volume](Voice& voice) { voice.volume = volume; });
}
void SetVoicePitch(VoiceType* pVoice, f32 pitch) {
    ChangeVoice(pVoice, [pitch](Voice& voice) { voice.pitch = pitch; });
}
void SetVoiceBiquadFilterParameter(VoiceType* pVoice, s32 filter, const TBiquadFilterParameter<f32>& parameter) {
    ChangeVoice(pVoice, [filter, parameter](Voice& voice) { voice.filters[filter].Set(parameter); });
}
void SetVoicePlayState(VoiceType* pVoice, VoiceType::PlayState state) {
    ChangeVoice(pVoice, [state](Voice& voice) { voice.SetState(state); });
}

bool AppendWaveBuffer(VoiceType* pVoice, const WaveBuffer* pBuffer) {
    Mixer& mixer = GetMixer();
    const host::ScopedLock lock(mixer.mutex);
    const int index = mixer.GetIndex(pVoice);
    Voice& voice = mixer.GetVoice(index);
    if (voice.source.GetHeldCount() + voice.appendedCount >= detail::VoiceSource::kMostWaiting) return false;
    DumpBuffer(index, voice.format, voice.sampleRate, *pBuffer);
    ++voice.appendedCount;
    mixer.Submit([index, pBuffer, buffer = *pBuffer](Mixer& later) {
        Voice& appended = later.GetVoice(index);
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
