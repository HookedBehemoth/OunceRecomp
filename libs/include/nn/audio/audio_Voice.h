#pragma once

#include "engine/engine_Boundary.h"
#include "nn/audio/audio_Types.h"

namespace nn::audio {

struct VoiceType {
    enum class PlayState : int { Started, Stopped, Paused };
    enum class SrcQuality : int;
    struct BehaviorOptions;

    detail::ObjectHandle handle;
};

/// The decoder's state where a buffer starts
struct AdpcmContext {
    u16 predictorScale;
    s16 history[2];
};
/// The coefficient pairs of a sound
struct AdpcmParameter {
    s16 coefficients[16];
};
/// A piece of a voice's sound: its samples from `start` to `end`
struct WaveBuffer {
    const u8* pBuffer;
    u64 size;
    s32 start, end;
    bool isLooped;
    bool isEndOfStream;
    const AdpcmContext* pContext;   ///< (Adpcm) may be null: the decoder goes on from the buffer before
    u64 contextSize;
};
static_assert(sizeof(WaveBuffer) == 0x30);

// All but Acquire takes effect with the next RequestUpdateAudioRenderer, and what the renderer did with the voice is seen from then
// on too

/// False: there are no more voices. parameter: Adpcm's coefficients, copied
GUEST_REPLACE_SDK(_ZN2nn5audio16AcquireVoiceSlotEPNS0_19AudioRendererConfigEPNS0_9VoiceTypeEiiNS0_12SampleFormatEiPKvmPKNS3_15BehaviorOptionsE)
bool AcquireVoiceSlot(AudioRendererConfig* pConfig, VoiceType* pVoice, s32 sampleRate, s32 channelCount, SampleFormat format, s32 priority,
                      const AdpcmParameter* pParameter, u64 parameterSize, const VoiceType::BehaviorOptions* pOptions);
/// The object is free for another voice at once
GUEST_REPLACE_SDK() void ReleaseVoiceSlot(AudioRendererConfig* pConfig, VoiceType* pVoice);
GUEST_REPLACE_SDK() bool IsVoiceValid(const VoiceType* pVoice);
GUEST_REPLACE_SDK() bool SetVoiceDestination(AudioRendererConfig* pConfig, VoiceType* pVoice, SubMixType* pDestination);
GUEST_REPLACE_SDK() bool SetVoiceDestination(AudioRendererConfig* pConfig, VoiceType* pVoice, FinalMixType* pDestination);
GUEST_REPLACE_SDK() bool SetVoiceDestination(AudioRendererConfig* pConfig, VoiceType* pVoice, SplitterType* pDestination);
GUEST_REPLACE_SDK() void ClearVoiceDestination(AudioRendererConfig* pConfig, VoiceType* pVoice);
/// How much of a channel goes to a buffer of the destination mix
GUEST_REPLACE_SDK() void SetVoiceMixVolume(VoiceType* pVoice, SubMixType* pDestination, f32 volume, s32 channel, s32 buffer);
GUEST_REPLACE_SDK() void SetVoiceMixVolume(VoiceType* pVoice, FinalMixType* pDestination, f32 volume, s32 channel, s32 buffer);
GUEST_REPLACE_SDK() void SetVoiceVolume(VoiceType* pVoice, f32 volume);
GUEST_REPLACE_SDK() void SetVoicePitch(VoiceType* pVoice, f32 pitch);
/// One of the voice's two
GUEST_REPLACE_SDK() void SetVoiceBiquadFilterParameter(VoiceType* pVoice, s32 filter, const TBiquadFilterParameter<f32>& parameter);
/// Stopped: the buffers that wait are released, and the sound begins anew
GUEST_REPLACE_SDK() void SetVoicePlayState(VoiceType* pVoice, VoiceType::PlayState state);
/// False: 32 of them wait. *pBuffer is copied; its address is what GetReleasedWaveBuffer gives back
GUEST_REPLACE_SDK() bool AppendWaveBuffer(VoiceType* pVoice, const WaveBuffer* pBuffer);
/// The oldest buffer that the voice is done with; null: none
GUEST_REPLACE_SDK() const WaveBuffer* GetReleasedWaveBuffer(VoiceType* pVoice);
/// The buffers that wait or play
GUEST_REPLACE_SDK() s32 GetWaveBufferCount(const VoiceType* pVoice);
GUEST_REPLACE_SDK() s64 GetVoicePlayedSampleCount(const VoiceType* pVoice);

GUEST_ANSWER_SDK(0, "false: the host's renderer drops no voice") bool IsVoiceDroppedFlagOn(const VoiceType* pVoice);
GUEST_ANSWER_SDK(0, "nothing to do: the host's renderer drops no voice") void SetVoicePriority(VoiceType* pVoice, s32 priority);
GUEST_ANSWER_SDK(0, "nothing to do: the host's renderer has one way to resample") void SetVoiceSrcQuality(VoiceType* pVoice, VoiceType::SrcQuality quality);

}  // namespace nn::audio
