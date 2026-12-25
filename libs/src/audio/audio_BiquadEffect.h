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
            const Frame* pIn = GetInput(buffers, channel);
            if (Frame* pOut = GetOutput(buffers, channel); pIn && pOut) m_Filter.Process(channel, *pIn, *pOut);
        }
    }
    void OnEnabled(bool isNowEnabled) override {
        if (isNowEnabled) Forget();
    }
    void OnInputOutput() override { Forget(); }
    void Forget() {
        for (f32 (&state)[2] : m_Filter.state) state[0] = state[1] = 0;
    }

    BiquadFilter m_Filter;
};

}  // namespace nn::audio::detail
