#pragma once

#include "nn/types.h"

namespace nn::audio::detail {

constexpr int kSampleRate = 48000;
constexpr int kFrameSamples = 240;        ///< of a frame: 5 ms
constexpr int kMostChannels = 8;          ///< of a voice, and of an effect
constexpr int kMostBuffers = 24;          ///< of a mix

/// A channel's samples of a frame, -1 to 1
struct Frame {
    f32 samples[kFrameSamples];
};

}  // namespace nn::audio::detail
