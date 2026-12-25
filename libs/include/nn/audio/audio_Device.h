#pragma once

#include "engine/engine_Boundary.h"
#include "nn/audio/audio_Types.h"
#include "nn/os/os_Event.h"

/// The output: one device, the PC's default, with the channels that the game mixes for
namespace nn::audio {

/// 6 for 5.1, else 2 (the audio_output setting)
GUEST_REPLACE_SDK() s32 GetActiveAudioDeviceChannelCountForOutput();
GUEST_REPLACE_SDK() void GetActiveAudioOutputDeviceName(AudioDeviceName* pOut);
GUEST_REPLACE_SDK() s32 ListAudioOutputDeviceName(AudioDeviceName* pOut, s32 count);
/// An event that is never set: the game sees one device from its start to its end
GUEST_REPLACE_SDK() u32 AcquireAudioOutputDeviceNotification(os::SystemEvent* pEvent);
/// 1: the PC's volume is the player's
GUEST_REPLACE_SDK() f32 GetAudioDeviceOutputVolume(const AudioDeviceName* pName);
GUEST_ANSWER_SDK(0, "nothing to do: the PC's volume is the player's") void SetAudioDeviceOutputVolume(const AudioDeviceName* pName, f32 volume);
GUEST_ANSWER_SDK(0, "nothing to do: the PC's volume is the player's") void SetDeviceOutputVolumeAutoTuneModeEnabled(bool isEnabled);
GUEST_ANSWER_SDK(0, "false: never enabled") bool IsDeviceOutputVolumeAutoTuneModeEnabled();

}  // namespace nn::audio
