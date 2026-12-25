#pragma once

#include "engine/engine_Boundary.h"
#include "nn/audio/audio_Types.h"

/// The microphone, for the ocarina that is played by voice or by an instrument. The game asks once, at its start, whether there is an
/// input device, and then opens two streams (one on the "true raw" device), 48 kHz, one channel, 16 bits, which it reads each frame
/// and finds the notes in itself. So there is always one, as on the console; without a microphone it hears silence
namespace nn::audio {

struct InputStreamType {
    detail::ObjectHandle handle;
};
struct StreamFormat {
    SampleFormat format;
    s32 channelCount;
    s32 sampleRate;
};
struct InputStreamStatistics {
    u64 values[3];   ///< the game looks at [1], what was lost
};

GUEST_REPLACE_SDK() s32 ListVirtualInputDevices(AudioDeviceName* pOut, s32 count);
GUEST_REPLACE_SDK(sdk(22)) u32 GetTrueRawAudioInputDevice(AudioDeviceName* pOut);
/// Holds the newest `frameCount` samples that were not read. An error: 4 are open
GUEST_REPLACE_SDK(_ZN2nn5audio15OpenInputStreamEPNS0_15InputStreamTypeEPvmRKNS0_15AudioDeviceNameERKNS0_12StreamFormatEi)
u32 OpenInputStream(InputStreamType* pStream, u8* pWorkBuffer, u64 size, const AudioDeviceName& device, const StreamFormat& format, s32 frameCount);
GUEST_REPLACE_SDK() void CloseInputStream(InputStreamType* pStream);
GUEST_REPLACE_SDK() u32 StartInputStream(InputStreamType* pStream);
GUEST_REPLACE_SDK() u32 StopInputStream(InputStreamType* pStream);
/// What was recorded and not read is dropped
GUEST_REPLACE_SDK() u32 PurgeInputStream(InputStreamType* pStream);
/// 2: started, else 1
GUEST_REPLACE_SDK() s32 GetInputStreamState(const InputStreamType* pStream);
GUEST_REPLACE_SDK() s32 GetInputStreamFilledFrameCount(const InputStreamType* pStream);
/// The samples read, at most `frameCount` of each channel
GUEST_REPLACE_SDK(_ZN2nn5audio15ReadInputStreamEPNS0_15InputStreamTypeEPvi) s32 ReadInputStream(InputStreamType* pStream, u8* pOut, s32 frameCount);
GUEST_REPLACE_SDK() InputStreamStatistics GetInputStreamStatistics(InputStreamType* pStream, bool isReset);

}  // namespace nn::audio
