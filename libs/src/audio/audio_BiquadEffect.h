#pragma once

#include "audio_BiquadFilter.h"
#include "audio_MixEffect.h"

namespace nn::audio::detail {

/// The biquad filter on some of a mix's buffers
class BiquadEffect final : public MixEffect {
public:
    static constexpr ObjectTag kTag = ObjectTag::BiquadFilter;

    explicit BiquadEffect(int mix) : MixEffect(kTag, mix, kMostInputs) {}

    void SetParameter(const TBiquadFilterParameter<f32>& parameter) {
        m_Filter.SetParameter(parameter);
        if (parameter.isEnabled != IsEnabled()) SetEnabled(parameter.isEnabled);
    }

private:
    void Apply(std::span<Frame> buffers) override {
        for (int channel = 0; channel < GetChannelCount(); ++channel) {
            m_Filter.Process(channel, GetInput(buffers, channel), GetOutput(buffers, channel));
        }
    }
    void OnEnabled(bool isNowEnabled) override {
        if (isNowEnabled) Forget();
    }
    void OnChannels() override { Forget(); }
    void Forget() {
        for (f32 (&state)[2] : m_Filter.state) state[0] = state[1] = 0;
    }

    BiquadFilter m_Filter;
};

}  // namespace nn::audio::detail
