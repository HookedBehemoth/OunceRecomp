#pragma once

#include "engine/engine_Boundary.h"
#include "nn/audio/audio_Types.h"

/// The effects on a mix, applied in the order in which they were added: the aux, the delay, the reverb and the biquad filter below, and
/// the I3DL2 reverb in audio_I3dl2Reverb.h. The others are taken and not applied (the dry sound goes through): the game's buses use none
namespace nn::audio {

struct AuxType {
    detail::ObjectHandle handle;
};
struct CaptureType;
struct CircularBufferSinkType;
struct DelayType {
    detail::ObjectHandle handle;
};
struct ReverbType {
    detail::ObjectHandle handle;
    // (the names are ours; the numbers and what they stand for the SDK's)
    enum class EarlyMode : int { Room, Chamber, Hall, Cathedral, Disabled };
    enum class LateMode : int { Room, Hall, Plate, Cathedral, Disabled };
};
struct BufferMixerType;
struct BiquadFilterType {
    detail::ObjectHandle handle;
};
struct CompressorType;
struct LightLimiterType {
    enum class ProcessingMode : int;
};

// Aux: The mix sent to the game, which gives it back changed. The sizes: samples of a frame x frames x channels, and the SDK's head
GUEST_REPLACE_SDK() u64 GetRequiredBufferSizeForAuxSendReturnBuffer(const AudioRendererParameter* pParameter, s32 frameCount, s32 channelCount);
GUEST_REPLACE_SDK(_ZN2nn5audio6AddAuxEPNS0_19AudioRendererConfigEPNS0_7AuxTypeEPNS0_10SubMixTypeEPvS7_m)
u32 AddAux(AudioRendererConfig* pConfig, AuxType* pAux, SubMixType* pMix, u8* pSendBuffer, u8* pReturnBuffer, u64 size);
GUEST_REPLACE_SDK(_ZN2nn5audio6AddAuxEPNS0_19AudioRendererConfigEPNS0_7AuxTypeEPNS0_12FinalMixTypeEPvS7_m)
u32 AddAux(AudioRendererConfig* pConfig, AuxType* pAux, FinalMixType* pMix, u8* pSendBuffer, u8* pReturnBuffer, u64 size);
GUEST_REPLACE_SDK() void RemoveAux(AudioRendererConfig* pConfig, AuxType* pAux, FinalMixType* pMix);
GUEST_REPLACE_SDK() void RemoveAux(AudioRendererConfig* pConfig, AuxType* pAux, SubMixType* pMix);
GUEST_REPLACE_SDK() s32 GetAuxSampleCount(const AuxType* pAux);
GUEST_REPLACE_SDK() bool IsAuxEnabled(const AuxType* pAux);
GUEST_REPLACE_SDK() bool IsAuxRemovable(const AuxType* pAux);
GUEST_REPLACE_SDK() s32 ReadAuxSendBuffer(AuxType* pAux, s32* pSamples, s32 sampleCount);
GUEST_REPLACE_SDK() void SetAuxEnabled(AuxType* pAux, bool isEnabled);
GUEST_REPLACE_SDK() void SetAuxInputOutput(AuxType* pAux, const s8* pInputs, const s8* pOutputs, s32 count);
GUEST_REPLACE_SDK() s32 WriteAuxReturnBuffer(AuxType* pAux, const s32* pSamples, s32 sampleCount);

// Capture: The mix for the game to read: it is never fed
GUEST_REPLACE_SDK() u64 GetRequiredBufferSizeForCapture(const AudioRendererParameter* pParameter, s32 sampleCount, s32 channelCount);
GUEST_ANSWER_SDK(0, "0 (success)", _ZN2nn5audio10AddCaptureEPNS0_19AudioRendererConfigEPNS0_11CaptureTypeEPNS0_10SubMixTypeEPvm)
u32 AddCapture(AudioRendererConfig* pConfig, CaptureType* pCapture, SubMixType* pMix, u8* pBuffer, u64 size);
GUEST_ANSWER_SDK(0, "0 (success)", _ZN2nn5audio10AddCaptureEPNS0_19AudioRendererConfigEPNS0_11CaptureTypeEPNS0_12FinalMixTypeEPvm)
u32 AddCapture(AudioRendererConfig* pConfig, CaptureType* pCapture, FinalMixType* pMix, u8* pBuffer, u64 size);
GUEST_ANSWER_SDK(0, "nothing to undo") void RemoveCapture(AudioRendererConfig* pConfig, CaptureType* pCapture, FinalMixType* pMix);
GUEST_ANSWER_SDK(0, "nothing to undo") void RemoveCapture(AudioRendererConfig* pConfig, CaptureType* pCapture, SubMixType* pMix);
GUEST_ANSWER_SDK(0, "no samples: it is never fed") s32 GetCaptureSampleCount(const CaptureType* pCapture);
GUEST_ANSWER_SDK(1, "true, as the game set it") bool IsCaptureEnabled(const CaptureType* pCapture);
GUEST_ANSWER_SDK(1, "true: nothing to wait for") bool IsCaptureRemovable(const CaptureType* pCapture);
GUEST_ANSWER_SDK(0, "no samples: it is never fed") s32 ReadCaptureBuffer(CaptureType* pCapture, s32* pSamples, s32 sampleCount);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetCaptureEnabled(CaptureType* pCapture, bool isEnabled);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetCaptureInput(CaptureType* pCapture, const s8* pInputs, s32 count);

// CircularBufferSink: The final mix for the game to read: it is never fed
GUEST_REPLACE_SDK()
u64 GetRequiredBufferSizeForCircularBufferSink(const AudioRendererParameter* pParameter, s32 channelCount, s32 sampleCount, SampleFormat format);
GUEST_ANSWER_SDK(0, "0 (success)", _ZN2nn5audio21AddCircularBufferSinkEPNS0_19AudioRendererConfigEPNS0_22CircularBufferSinkTypeEPNS0_12FinalMixTypeEPKaiPvmNS0_12SampleFormatE)
u32 AddCircularBufferSink(AudioRendererConfig* pConfig, CircularBufferSinkType* pSink, FinalMixType* pMix, const s8* pInputs, s32 count, u8* pBuffer, u64 size, SampleFormat format);
GUEST_ANSWER_SDK(0, "nothing to undo") void RemoveCircularBufferSink(AudioRendererConfig* pConfig, CircularBufferSinkType* pSink, FinalMixType* pMix);
GUEST_ANSWER_SDK(0, "no samples: it is never fed", _ZN2nn5audio22ReadCircularBufferSinkEPNS0_22CircularBufferSinkTypeEPvm)
u64 ReadCircularBufferSink(CircularBufferSinkType* pSink, u8* pBuffer, u64 size);

// Delay: An echo, with 1, 2, 4 or 6 channels
GUEST_ANSWER_SDK(0x10000, "a buffer the host does not use", _ZN2nn5audio29GetRequiredBufferSizeForDelayENS_8TimeSpanEii)
u64 GetRequiredBufferSizeForDelay(s64 time, s32 sampleRate, s32 channelCount);
GUEST_REPLACE_SDK(_ZN2nn5audio8AddDelayEPNS0_19AudioRendererConfigEPNS0_9DelayTypeEPvmPNS0_10SubMixTypeENS_8TimeSpanEi)
u32 AddDelay(AudioRendererConfig* pConfig, DelayType* pDelay, u8* pBuffer, u64 size, SubMixType* pMix, s64 time, s32 channelCount);
GUEST_REPLACE_SDK(_ZN2nn5audio8AddDelayEPNS0_19AudioRendererConfigEPNS0_9DelayTypeEPvmPNS0_12FinalMixTypeENS_8TimeSpanEi)
u32 AddDelay(AudioRendererConfig* pConfig, DelayType* pDelay, u8* pBuffer, u64 size, FinalMixType* pMix, s64 time, s32 channelCount);
GUEST_REPLACE_SDK() void RemoveDelay(AudioRendererConfig* pConfig, DelayType* pDelay, FinalMixType* pMix);
GUEST_REPLACE_SDK() void RemoveDelay(AudioRendererConfig* pConfig, DelayType* pDelay, SubMixType* pMix);
GUEST_REPLACE_SDK() s64 GetDelayTime(const DelayType* pDelay);
GUEST_REPLACE_SDK() bool IsDelayEnabled(const DelayType* pDelay);
GUEST_REPLACE_SDK() bool IsDelayRemovable(const DelayType* pDelay);
GUEST_REPLACE_SDK() void SetDelayChannelSpread(DelayType* pDelay, f32 value);
GUEST_REPLACE_SDK() void SetDelayDryGain(DelayType* pDelay, f32 value);
GUEST_REPLACE_SDK() void SetDelayEnabled(DelayType* pDelay, bool isEnabled);
GUEST_REPLACE_SDK() void SetDelayFeedbackGain(DelayType* pDelay, f32 value);
GUEST_REPLACE_SDK() void SetDelayInGain(DelayType* pDelay, f32 value);
GUEST_REPLACE_SDK() void SetDelayInputOutput(DelayType* pDelay, const s8* pInputs, const s8* pOutputs, s32 count);
GUEST_REPLACE_SDK() void SetDelayLowPassAmount(DelayType* pDelay, f32 value);
GUEST_REPLACE_SDK(_ZN2nn5audio12SetDelayTimeEPNS0_9DelayTypeENS_8TimeSpanE) void SetDelayTime(DelayType* pDelay, s64 time);

// Reverb: The gains and ratios from 0 to 1. A mode that is none of the SDK's ends the program
GUEST_ANSWER_SDK(0x10000, "a buffer the host does not use") u64 GetRequiredBufferSizeForReverb(s32 sampleRate, s32 channelCount);
GUEST_REPLACE_SDK(_ZN2nn5audio9AddReverbEPNS0_19AudioRendererConfigEPNS0_10ReverbTypeEPvmPNS0_10SubMixTypeEi)
u32 AddReverb(AudioRendererConfig* pConfig, ReverbType* pReverb, u8* pBuffer, u64 size, SubMixType* pMix, s32 channelCount);
GUEST_REPLACE_SDK(_ZN2nn5audio9AddReverbEPNS0_19AudioRendererConfigEPNS0_10ReverbTypeEPvmPNS0_12FinalMixTypeEi)
u32 AddReverb(AudioRendererConfig* pConfig, ReverbType* pReverb, u8* pBuffer, u64 size, FinalMixType* pMix, s32 channelCount);
GUEST_REPLACE_SDK() void RemoveReverb(AudioRendererConfig* pConfig, ReverbType* pReverb, FinalMixType* pMix);
GUEST_REPLACE_SDK() void RemoveReverb(AudioRendererConfig* pConfig, ReverbType* pReverb, SubMixType* pMix);
GUEST_REPLACE_SDK() void GetReverbInputOutput(const ReverbType* pReverb, s8* pInputs, s8* pOutputs, s32* pOutCount, s32 count);
GUEST_REPLACE_SDK() bool IsReverbEnabled(const ReverbType* pReverb);
GUEST_REPLACE_SDK() bool IsReverbRemovable(const ReverbType* pReverb);
GUEST_REPLACE_SDK() void SetReverbColoration(ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK(_ZN2nn5audio18SetReverbDecayTimeEPNS0_10ReverbTypeENS_8TimeSpanE)
void SetReverbDecayTime(ReverbType* pReverb, s64 time);
GUEST_REPLACE_SDK() void SetReverbDryGain(ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() void SetReverbEarlyGain(ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() void SetReverbEarlyMode(ReverbType* pReverb, ReverbType::EarlyMode mode);
GUEST_REPLACE_SDK() void SetReverbEnabled(ReverbType* pReverb, bool isEnabled);
GUEST_REPLACE_SDK() void SetReverbHighFrequencyDecayRatio(ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() void SetReverbInputOutput(ReverbType* pReverb, const s8* pInputs, const s8* pOutputs, s32 count);
GUEST_REPLACE_SDK() void SetReverbLateGain(ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK() void SetReverbLateMode(ReverbType* pReverb, ReverbType::LateMode mode);
GUEST_REPLACE_SDK() void SetReverbOutGain(ReverbType* pReverb, f32 value);
GUEST_REPLACE_SDK(_ZN2nn5audio21SetReverbPredelayTimeEPNS0_10ReverbTypeENS_8TimeSpanE)
void SetReverbPredelayTime(ReverbType* pReverb, s64 time);
GUEST_REPLACE_SDK() void SetReverbReverbGain(ReverbType* pReverb, f32 value);

// BufferMixer: Buffers of a mix into others of it
GUEST_ANSWER_SDK(0, "0 (success)") u32 AddBufferMixer(AudioRendererConfig* pConfig, BufferMixerType* pBufferMixer, FinalMixType* pMix);
GUEST_ANSWER_SDK(0, "0 (success)") u32 AddBufferMixer(AudioRendererConfig* pConfig, BufferMixerType* pBufferMixer, SubMixType* pMix);
GUEST_ANSWER_SDK(0, "nothing to undo") void RemoveBufferMixer(AudioRendererConfig* pConfig, BufferMixerType* pBufferMixer, FinalMixType* pMix);
GUEST_ANSWER_SDK(0, "nothing to undo") void RemoveBufferMixer(AudioRendererConfig* pConfig, BufferMixerType* pBufferMixer, SubMixType* pMix);
GUEST_ANSWER_SDK(0, "false: not applied") bool IsBufferMixerEnabled(const BufferMixerType* pBufferMixer);
GUEST_ANSWER_SDK(1, "true: nothing to wait for") bool IsBufferMixerRemovable(const BufferMixerType* pBufferMixer);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetBufferMixerEnabled(BufferMixerType* pBufferMixer, bool isEnabled);
GUEST_ANSWER_SDK(0, "nothing to do: not applied")
void SetBufferMixerInputOutput(BufferMixerType* pBufferMixer, const s8* pInputs, const s8* pOutputs, s32 count);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetBufferMixerVolume(BufferMixerType* pBufferMixer, s32 index, f32 value);

// BiquadFilter: Of a mix's buffers
GUEST_REPLACE_SDK() u32 AddBiquadFilter(AudioRendererConfig* pConfig, BiquadFilterType* pBiquadFilter, FinalMixType* pMix);
GUEST_REPLACE_SDK() u32 AddBiquadFilter(AudioRendererConfig* pConfig, BiquadFilterType* pBiquadFilter, SubMixType* pMix);
GUEST_REPLACE_SDK() void RemoveBiquadFilter(AudioRendererConfig* pConfig, BiquadFilterType* pBiquadFilter, FinalMixType* pMix);
GUEST_REPLACE_SDK() void RemoveBiquadFilter(AudioRendererConfig* pConfig, BiquadFilterType* pBiquadFilter, SubMixType* pMix);
GUEST_REPLACE_SDK() bool IsBiquadFilterEnabled(const BiquadFilterType* pBiquadFilter);
GUEST_REPLACE_SDK() bool IsBiquadFilterRemovable(const BiquadFilterType* pBiquadFilter);
GUEST_REPLACE_SDK() void SetBiquadFilterEnabled(BiquadFilterType* pBiquadFilter, bool isEnabled);
GUEST_REPLACE_SDK()
void SetBiquadFilterInputOutput(BiquadFilterType* pBiquadFilter, const s8* pInputs, const s8* pOutputs, s32 count);
GUEST_REPLACE_SDK()
void SetBiquadFilterParameter(BiquadFilterType* pBiquadFilter, const TBiquadFilterParameter<f32>& parameter);

// Compressor
GUEST_ANSWER_SDK(0, "0 (success)") u32 AddCompressor(AudioRendererConfig* pConfig, CompressorType* pCompressor, FinalMixType* pMix, s32 channelCount);
GUEST_ANSWER_SDK(0, "0 (success)") u32 AddCompressor(AudioRendererConfig* pConfig, CompressorType* pCompressor, SubMixType* pMix, s32 channelCount);
GUEST_ANSWER_SDK(0, "nothing to undo") void RemoveCompressor(AudioRendererConfig* pConfig, CompressorType* pCompressor, FinalMixType* pMix);
GUEST_ANSWER_SDK(0, "nothing to undo") void RemoveCompressor(AudioRendererConfig* pConfig, CompressorType* pCompressor, SubMixType* pMix);
GUEST_REPLACE_SDK() void GetCompressorInputOutput(const CompressorType* pCompressor, s8* pInputs, s8* pOutputs, s32* pOutCount, s32 count);
GUEST_ANSWER_SDK(0, "false: not applied") bool IsCompressorEnabled(const CompressorType* pCompressor);
GUEST_ANSWER_SDK(1, "true: nothing to wait for") bool IsCompressorRemovable(const CompressorType* pCompressor);
GUEST_ANSWER_SDK(0, "nothing to do: not applied", _ZN2nn5audio23SetCompressorAttackTimeEPNS0_14CompressorTypeENS_8TimeSpanE)
void SetCompressorAttackTime(CompressorType* pCompressor, s64 time);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetCompressorEnabled(CompressorType* pCompressor, bool isEnabled);
GUEST_ANSWER_SDK(0, "nothing to do: not applied")
void SetCompressorInputOutput(CompressorType* pCompressor, const s8* pInputs, const s8* pOutputs, s32 count);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetCompressorMakeupGainEnabled(CompressorType* pCompressor, bool isEnabled);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetCompressorOutGain(CompressorType* pCompressor, f32 value);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetCompressorRatio(CompressorType* pCompressor, f32 value);
GUEST_ANSWER_SDK(0, "nothing to do: not applied", _ZN2nn5audio24SetCompressorReleaseTimeEPNS0_14CompressorTypeENS_8TimeSpanE)
void SetCompressorReleaseTime(CompressorType* pCompressor, s64 time);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetCompressorThreshold(CompressorType* pCompressor, f32 value);

// LightLimiter: A limiter. The host has one, on what goes to the speakers: its gains, threshold and switch are applied, the rest is the host's own
GUEST_ANSWER_SDK(0x1000, "a buffer the host does not use", _ZN2nn5audio36GetRequiredBufferSizeForLightLimiterENS_8TimeSpanEii)
u64 GetRequiredBufferSizeForLightLimiter(s64 time, s32 sampleRate, s32 channelCount);
GUEST_ANSWER_SDK(0, "0 (success)", _ZN2nn5audio15AddLightLimiterEPNS0_19AudioRendererConfigEPNS0_16LightLimiterTypeEPvmPNS0_10SubMixTypeENS_8TimeSpanEi)
u32 AddLightLimiter(AudioRendererConfig* pConfig, LightLimiterType* pLightLimiter, u8* pBuffer, u64 size, SubMixType* pMix, s64 time, s32 channelCount);
GUEST_ANSWER_SDK(0, "0 (success)", _ZN2nn5audio15AddLightLimiterEPNS0_19AudioRendererConfigEPNS0_16LightLimiterTypeEPvmPNS0_12FinalMixTypeENS_8TimeSpanEi)
u32 AddLightLimiter(AudioRendererConfig* pConfig, LightLimiterType* pLightLimiter, u8* pBuffer, u64 size, FinalMixType* pMix, s64 time, s32 channelCount);
GUEST_ANSWER_SDK(0, "nothing to undo") void RemoveLightLimiter(AudioRendererConfig* pConfig, LightLimiterType* pLightLimiter, FinalMixType* pMix);
GUEST_ANSWER_SDK(0, "nothing to undo") void RemoveLightLimiter(AudioRendererConfig* pConfig, LightLimiterType* pLightLimiter, SubMixType* pMix);
GUEST_REPLACE_SDK() void GetLightLimiterInputOutput(const LightLimiterType* pLightLimiter, s8* pInputs, s8* pOutputs, s32* pOutCount, s32 count);
GUEST_ANSWER_SDK(0, "0 ns: not applied") s64 GetLightLimiterLookAheadTime(const LightLimiterType* pLightLimiter);
GUEST_REPLACE_SDK() bool IsLightLimiterEnabled(const LightLimiterType* pLightLimiter);
GUEST_ANSWER_SDK(1, "true: nothing to wait for") bool IsLightLimiterRemovable(const LightLimiterType* pLightLimiter);
GUEST_ANSWER_SDK(0, "nothing to do: not applied", _ZN2nn5audio25SetLightLimiterAttackTimeEPNS0_16LightLimiterTypeENS_8TimeSpanE)
void SetLightLimiterAttackTime(LightLimiterType* pLightLimiter, s64 time);
GUEST_REPLACE_SDK() void SetLightLimiterEnabled(LightLimiterType* pLightLimiter, bool isEnabled);
GUEST_REPLACE_SDK() void SetLightLimiterInputGain(LightLimiterType* pLightLimiter, f32 value);
GUEST_ANSWER_SDK(0, "nothing to do: not applied")
void SetLightLimiterInputOutput(LightLimiterType* pLightLimiter, const s8* pInputs, const s8* pOutputs, s32 count);
GUEST_ANSWER_SDK(0, "nothing to do: not applied", _ZN2nn5audio28SetLightLimiterLookAheadTimeEPNS0_16LightLimiterTypeENS_8TimeSpanE)
void SetLightLimiterLookAheadTime(LightLimiterType* pLightLimiter, s64 time);
GUEST_REPLACE_SDK() void SetLightLimiterOutputGain(LightLimiterType* pLightLimiter, f32 value);
GUEST_ANSWER_SDK(0, "nothing to do: not applied") void SetLightLimiterProcessingMode(LightLimiterType* pLightLimiter, LightLimiterType::ProcessingMode mode);
GUEST_ANSWER_SDK(0, "nothing to do: not applied", _ZN2nn5audio26SetLightLimiterReleaseTimeEPNS0_16LightLimiterTypeENS_8TimeSpanE)
void SetLightLimiterReleaseTime(LightLimiterType* pLightLimiter, s64 time);
GUEST_REPLACE_SDK() void SetLightLimiterThreshold(LightLimiterType* pLightLimiter, f32 value);

}  // namespace nn::audio
