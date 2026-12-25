#include "nn/audio/audio_Device.h"

#include "audio_Output.h"
#include "host/host_Log.h"

namespace nn::audio {

namespace {

constexpr AudioDeviceName kOutput{"MainAudioOut"};

}  // namespace

u64 GetSampleByteSize(SampleFormat format) {
    switch (format) {
    case SampleFormat::PcmInt8: return 1;
    case SampleFormat::PcmInt16: return 2;
    case SampleFormat::PcmInt24: return 3;
    case SampleFormat::PcmInt32:
    case SampleFormat::PcmFloat: return 4;
    case SampleFormat::Adpcm:
    case SampleFormat::Invalid: break;
    }
    host::Fatal("nn::audio: a sample of format %d has no size", static_cast<int>(format));
}

s32 GetActiveAudioDeviceChannelCountForOutput() { return detail::GetOutput().GetSpeakerCount(); }
void GetActiveAudioOutputDeviceName(AudioDeviceName* pOut) { *pOut = kOutput; }
s32 ListAudioOutputDeviceName(AudioDeviceName* pOut, s32 count) {
    if (count <= 0) return 0;
    *pOut = kOutput;
    return 1;
}
u32 AcquireAudioOutputDeviceNotification(os::SystemEvent* pEvent) { return os::CreateSystemEvent(&pEvent->base, os::EventClearMode_AutoClear, true); }
f32 GetAudioDeviceOutputVolume(const AudioDeviceName*) { return 1; }   // DEVIATION(audio-output-volume)

}  // namespace nn::audio
