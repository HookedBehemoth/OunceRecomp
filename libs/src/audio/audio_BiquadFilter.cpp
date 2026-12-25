#include "audio_BiquadFilter.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace nn::audio::detail {

void BiquadFilter::SetParameter(const TBiquadFilterParameter<f32>& parameter) {
    std::copy(std::begin(parameter.numerator), std::end(parameter.numerator), numerator);
    std::copy(std::begin(parameter.denominator), std::end(parameter.denominator), denominator);
}

void BiquadFilter::Process(int channel, const Frame& in, Frame& out) {   // (transposed direct form II)
    f32 first = state[channel][0], second = state[channel][1];
    for (int i = 0; i < kFrameSamples; ++i) {
        const f32 sample = in.samples[i], value = numerator[0] * sample + first;
        first = numerator[1] * sample + denominator[0] * value + second;
        second = numerator[2] * sample + denominator[1] * value;
        out.samples[i] = value;
    }
    if (!std::isfinite(first) || !std::isfinite(second)) {   // (blown up: silence and anew, rather than a burst at full scale)
        first = second = 0;
        out = {};
    }
    state[channel][0] = first, state[channel][1] = second;
}

}  // namespace nn::audio::detail
