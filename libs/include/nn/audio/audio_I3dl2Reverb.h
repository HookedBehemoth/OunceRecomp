#pragma once

#include "engine/engine_Boundary.h"
#include "nn/audio/audio_Types.h"

/// The I3DL2 reverb on a mix. The gains are in millibels, the times in ns (nn::TimeSpan)
namespace nn::audio {

struct I3dl2ReverbType {
    detail::ObjectHandle handle;
};

GUEST_ANSWER_SDK(0x10000, "a buffer the host does not use") u64 GetRequiredBufferSizeForI3dl2Reverb(s32 sampleRate, s32 channelCount);
/// On from the start. An error: there are too many effects, or the mix is none
GUEST_REPLACE_SDK(_ZN2nn5audio14AddI3dl2ReverbEPNS0_19AudioRendererConfigEPNS0_15I3dl2ReverbTypeEPvmPNS0_10SubMixTypeEi)
u32 AddI3dl2Reverb(AudioRendererConfig* pConfig, I3dl2ReverbType* pReverb, u8* pBuffer, u64 size, SubMixType* pMix, s32 channelCount);
GUEST_REPLACE_SDK(_ZN2nn5audio14AddI3dl2ReverbEPNS0_19AudioRendererConfigEPNS0_15I3dl2ReverbTypeEPvmPNS0_12FinalMixTypeEi)
u32 AddI3dl2Reverb(AudioRendererConfig* pConfig, I3dl2ReverbType* pReverb, u8* pBuffer, u64 size, FinalMixType* pMix, s32 channelCount);
GUEST_REPLACE_SDK() void RemoveI3dl2Reverb(AudioRendererConfig* pConfig, I3dl2ReverbType* pReverb, SubMixType* pMix);
GUEST_REPLACE_SDK() void RemoveI3dl2Reverb(AudioRendererConfig* pConfig, I3dl2ReverbType* pReverb, FinalMixType* pMix);
GUEST_REPLACE_SDK() bool IsI3dl2ReverbRemovable(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetI3dl2ReverbEnabled(I3dl2ReverbType* pReverb, bool isEnabled);
GUEST_REPLACE_SDK() bool IsI3dl2ReverbEnabled(const I3dl2ReverbType* pReverb);
/// The mix's buffers that it reads and writes, a pair a channel
GUEST_REPLACE_SDK() void SetI3dl2ReverbInputOutput(I3dl2ReverbType* pReverb, const s8* pInputs, const s8* pOutputs, s32 count);
GUEST_REPLACE_SDK() void GetI3dl2ReverbInputOutput(const I3dl2ReverbType* pReverb, s8* pInputs, s8* pOutputs, s32* pOutCount, s32 count);

GUEST_REPLACE_SDK() void SetI3dl2ReverbRoomGain(I3dl2ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() f32 GetI3dl2ReverbRoomGain(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetI3dl2ReverbRoomHfGain(I3dl2ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() f32 GetI3dl2ReverbRoomHfGain(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetI3dl2ReverbReflectionsGain(I3dl2ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() f32 GetI3dl2ReverbReflectionsGain(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetI3dl2ReverbReverbGain(I3dl2ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() f32 GetI3dl2ReverbReverbGain(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetI3dl2ReverbLateReverbHfDecayRatio(I3dl2ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() f32 GetI3dl2ReverbLateReverbHfDecayRatio(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetI3dl2ReverbLateReverbDiffusion(I3dl2ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() f32 GetI3dl2ReverbLateReverbDiffusion(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetI3dl2ReverbLateReverbDensity(I3dl2ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() f32 GetI3dl2ReverbLateReverbDensity(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetI3dl2ReverbHfReference(I3dl2ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() f32 GetI3dl2ReverbHfReference(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetI3dl2ReverbDryGain(I3dl2ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() f32 GetI3dl2ReverbDryGain(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK(_ZN2nn5audio33SetI3dl2ReverbLateReverbDecayTimeEPNS0_15I3dl2ReverbTypeENS_8TimeSpanE)
void SetI3dl2ReverbLateReverbDecayTime(I3dl2ReverbType* pReverb, s64 time);
GUEST_REPLACE_SDK() s64 GetI3dl2ReverbLateReverbDecayTime(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK(_ZN2nn5audio33SetI3dl2ReverbReflectionDelayTimeEPNS0_15I3dl2ReverbTypeENS_8TimeSpanE)
void SetI3dl2ReverbReflectionDelayTime(I3dl2ReverbType* pReverb, s64 time);
GUEST_REPLACE_SDK() s64 GetI3dl2ReverbReflectionDelayTime(const I3dl2ReverbType* pReverb);
GUEST_REPLACE_SDK(_ZN2nn5audio33SetI3dl2ReverbLateReverbDelayTimeEPNS0_15I3dl2ReverbTypeENS_8TimeSpanE)
void SetI3dl2ReverbLateReverbDelayTime(I3dl2ReverbType* pReverb, s64 time);
GUEST_REPLACE_SDK() s64 GetI3dl2ReverbLateReverbDelayTime(const I3dl2ReverbType* pReverb);

}  // namespace nn::audio
