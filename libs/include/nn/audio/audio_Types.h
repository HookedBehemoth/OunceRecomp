#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

/// The sound of the game: a graph of voices, mixes, splitters and effects that it builds and changes, which the host renders and
/// plays (libs/src/audio)
namespace nn::audio {

namespace detail {
/// Which one of the host's an object of the game's is, in the object's first word, where the SDK has a pointer
struct ObjectHandle {
    u32 index;
    u32 tag;   ///< an ObjectTag; anything else: the object was not acquired
};
enum class ObjectTag : u32 { Voice = 0x41554401, Mix, Splitter, MemoryPool, I3dl2Reverb, InputStream, Aux, BiquadFilter, Reverb, Delay };
}  // namespace detail

enum class SampleFormat : int { Invalid, PcmInt8, PcmInt16, PcmInt24, PcmInt32, PcmFloat, Adpcm };
/// 1 to 4 bytes; a format without a fixed size ends the program, as the SDK does
GUEST_REPLACE_SDK() u64 GetSampleByteSize(SampleFormat format);

struct AudioDeviceName {
    char name[256];
};

struct AudioRendererHandle {
    u64 value;
};
struct AudioRendererConfig;   ///< (the host's is one, and not here)
struct AudioRendererParameter {
    s32 sampleRate;
    s32 sampleCount;   ///< of a frame
    s32 mixBufferCount, subMixCount, voiceCount, sinkCount, effectCount, performanceFrameCount;
    bool isVoiceDropEnabled;
    s32 splitterCount, splitterSendChannelCount;
    s32 renderingDevice, executionMode;
    u32 revision;
};
static_assert(sizeof(AudioRendererParameter) == 0x38 && NN_OFFSETOF(AudioRendererParameter, splitterCount) == 0x24 && NN_OFFSETOF(AudioRendererParameter, revision) == 0x34);

struct FinalMixType {
    detail::ObjectHandle handle;
};
struct SubMixType {
    detail::ObjectHandle handle;
};
struct SplitterType {
    detail::ObjectHandle handle;
};
struct DeviceSinkType;
struct MemoryPoolType {
    detail::ObjectHandle handle;
};

/// Two poles and two zeros; the denominator is added: a one-pole low pass is b0 = 1 - p, a1 = p
template <typename T>
struct TBiquadFilterParameter {
    bool isEnabled;
    T numerator[3];
    T denominator[2];
};
static_assert(sizeof(TBiquadFilterParameter<f32>) == 0x18);

}  // namespace nn::audio
