#pragma once

#include "audio_Frame.h"
#include "nn/audio/audio_Types.h"

namespace nn::audio::detail {

/// Two poles and two zeros over the channels of a voice or of a mix, each with its own past
struct BiquadFilter {
    f32 numerator[3] = {}, denominator[2] = {};
    f32 state[kMostChannels][2] = {};

    void SetParameter(const TBiquadFilterParameter<f32>& parameter);
    /// in and out may be the same frame
    void Process(int channel, const Frame& in, Frame& out);
};

/// One of a voice, or of the way from a splitter to a mix. Switched on, it has no past
struct SwitchedFilter : BiquadFilter {
    bool isEnabled = false;

    void Set(const TBiquadFilterParameter<f32>& parameter) {
        if (parameter.isEnabled && !isEnabled) *this = {};
        isEnabled = parameter.isEnabled;
        SetParameter(parameter);
    }
};

}  // namespace nn::audio::detail
