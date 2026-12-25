#pragma once

#include "engine/engine_Boundary.h"
#include "nn/audio/audio_Types.h"
#include "nn/os/os_Event.h"

namespace nn::audio {

/// The SDK's defaults
GUEST_REPLACE_SDK() void InitializeAudioRendererParameter(AudioRendererParameter* pOut);
/// The host's one renderer. *pEvent is set after each frame, 200 times a second, while it runs
GUEST_REPLACE_SDK(_ZN2nn5audio17OpenAudioRendererEPNS0_19AudioRendererHandleEPNS_2os11SystemEventERKNS0_22AudioRendererParameterEPvm)
u32 OpenAudioRenderer(AudioRendererHandle* pOut, os::SystemEvent* pEvent, const AudioRendererParameter& parameter, u8* pWorkBuffer, u64 size);
GUEST_REPLACE_SDK() u32 StartAudioRenderer(AudioRendererHandle handle);
GUEST_REPLACE_SDK() void StopAudioRenderer(AudioRendererHandle handle);
GUEST_REPLACE_SDK() void CloseAudioRenderer(AudioRendererHandle handle);
/// All that was changed since the last one takes effect together
GUEST_REPLACE_SDK() u32 RequestUpdateAudioRenderer(AudioRendererHandle handle, const AudioRendererConfig* pConfig);
GUEST_REPLACE_SDK() s64 GetAudioRendererElapsedFrameCount(const AudioRendererConfig* pConfig);
/// 1: none is dropped
GUEST_REPLACE_SDK() f32 GetAudioRendererVoiceDropParameter(AudioRendererHandle handle);
GUEST_ANSWER_SDK(0, "nothing to do: the host's renderer drops no voice") void SetAudioRendererVoiceDropParameter(AudioRendererHandle handle, f32 parameter);

// What the game sets aside for the renderer: the host uses none of it
GUEST_ANSWER_SDK(0x10000, "a buffer the host does not use") u64 GetAudioRendererWorkBufferSize(const AudioRendererParameter& parameter);
GUEST_ANSWER_SDK(0x10000, "a buffer the host does not use") u64 GetAudioRendererConfigWorkBufferSize(const AudioRendererParameter& parameter);
GUEST_ANSWER_SDK(0x1000, "a buffer the host does not use") u64 GetRequiredBufferSizeForPerformanceFrames(const AudioRendererParameter& parameter);
GUEST_ANSWER_SDK(0, "nothing to do: the host's graph is one, and no part of the config", _ZN2nn5audio29InitializeAudioRendererConfigEPNS0_19AudioRendererConfigERKNS0_22AudioRendererParameterEPvm)
void InitializeAudioRendererConfig(AudioRendererConfig* pConfig, const AudioRendererParameter& parameter, u8* pWorkBuffer, u64 size);

// The memory that sounds are in: the host reads all of it
GUEST_REPLACE_SDK(_ZN2nn5audio17AcquireMemoryPoolEPNS0_19AudioRendererConfigEPNS0_14MemoryPoolTypeEPvm)
bool AcquireMemoryPool(AudioRendererConfig* pConfig, MemoryPoolType* pPool, u8* pAddress, u64 size);
GUEST_REPLACE_SDK() void ReleaseMemoryPool(AudioRendererConfig* pConfig, MemoryPoolType* pPool);
GUEST_REPLACE_SDK(_ZN2nn5audio20GetMemoryPoolAddressEPKNS0_14MemoryPoolTypeE) u8* GetMemoryPoolAddress(const MemoryPoolType* pPool);
GUEST_REPLACE_SDK() u64 GetMemoryPoolSize(const MemoryPoolType* pPool);
GUEST_ANSWER_SDK(1, "true: done at once") bool RequestAttachMemoryPool(MemoryPoolType* pPool);
GUEST_ANSWER_SDK(1, "true: done at once") bool RequestDetachMemoryPool(MemoryPoolType* pPool);
GUEST_ANSWER_SDK(1, "true: the host reads all memory") bool IsMemoryPoolAttached(const MemoryPoolType* pPool);

// Mixes: sub mixes into each other and at last into the final one. False: there are no more
GUEST_REPLACE_SDK() bool AcquireFinalMix(AudioRendererConfig* pConfig, FinalMixType* pMix, s32 bufferCount);
GUEST_REPLACE_SDK() bool AcquireSubMix(AudioRendererConfig* pConfig, SubMixType* pMix, s32 sampleRate, s32 bufferCount);
GUEST_REPLACE_SDK() void ReleaseFinalMix(AudioRendererConfig* pConfig, FinalMixType* pMix);
GUEST_REPLACE_SDK() void ReleaseSubMix(AudioRendererConfig* pConfig, SubMixType* pMix);
GUEST_REPLACE_SDK() void SetFinalMixVolume(FinalMixType* pMix, f32 volume);
GUEST_REPLACE_SDK() void SetSubMixVolume(SubMixType* pMix, f32 volume);
GUEST_REPLACE_SDK() void SetSubMixDestination(AudioRendererConfig* pConfig, SubMixType* pMix, FinalMixType* pDestination);
GUEST_REPLACE_SDK() void SetSubMixDestination(AudioRendererConfig* pConfig, SubMixType* pMix, SubMixType* pDestination);
/// The host has none of these: the mix goes nowhere
GUEST_REPLACE_SDK() void SetSubMixDestination(AudioRendererConfig* pConfig, SubMixType* pMix, SplitterType* pDestination);
GUEST_REPLACE_SDK() void ClearSubMixDestination(AudioRendererConfig* pConfig, SubMixType* pMix);
GUEST_REPLACE_SDK() void SetSubMixMixVolume(SubMixType* pMix, FinalMixType* pDestination, f32 volume, s32 from, s32 to);
GUEST_REPLACE_SDK() void SetSubMixMixVolume(SubMixType* pMix, SubMixType* pDestination, f32 volume, s32 from, s32 to);

// Splitters: a voice into several mixes
GUEST_REPLACE_SDK() bool AcquireSplitter(AudioRendererConfig* pConfig, SplitterType* pSplitter, s32 sampleRate, s32 channelCount, s32 destinationCount);
GUEST_REPLACE_SDK() void ReleaseSplitter(AudioRendererConfig* pConfig, SplitterType* pSplitter);
GUEST_REPLACE_SDK() void SetSplitterDestination(AudioRendererConfig* pConfig, SplitterType* pSplitter, s32 destination, SubMixType* pMix);
GUEST_REPLACE_SDK() void SetSplitterDestination(AudioRendererConfig* pConfig, SplitterType* pSplitter, s32 destination, FinalMixType* pMix);
GUEST_REPLACE_SDK() void SetSplitterMixVolume(SplitterType* pSplitter, s32 destination, SubMixType* pMix, f32 volume, s32 channel, s32 buffer);
GUEST_REPLACE_SDK() void SetSplitterMixVolume(SplitterType* pSplitter, s32 destination, FinalMixType* pMix, f32 volume, s32 channel, s32 buffer);
/// One of the two filters on the way to a destination, of all channels
GUEST_REPLACE_SDK()
void SetSplitterBiquadFilterParameter(SplitterType* pSplitter, s32 destination, FinalMixType* pMix, s32 filter, const TBiquadFilterParameter<f32>& parameter);
GUEST_REPLACE_SDK()
void SetSplitterBiquadFilterParameter(SplitterType* pSplitter, s32 destination, SubMixType* pMix, s32 filter, const TBiquadFilterParameter<f32>& parameter);

/// The buffers of the final mix that go to the speakers: front left, right, centre, low, rear left, right
GUEST_REPLACE_SDK() u32 AddDeviceSink(AudioRendererConfig* pConfig, DeviceSinkType* pSink, FinalMixType* pMix, const s8* pInputs, s32 inputCount, const char* pDeviceName);
GUEST_REPLACE_SDK() void RemoveDeviceSink(AudioRendererConfig* pConfig, DeviceSinkType* pSink, FinalMixType* pMix);

}  // namespace nn::audio
