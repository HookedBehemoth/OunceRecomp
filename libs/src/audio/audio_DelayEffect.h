#pragma once

#include "audio_DelayLine.h"
#include "audio_MixEffect.h"

namespace nn::audio::detail {

/// An echo: each channel through a line that it feeds again, with a part of its neighbours' and without its high frequencies. The same
/// samples as the SDK's own (nn::audio::ApplyDelayEffect)
class DelayEffect final : public MixEffect {
public:
    static constexpr ObjectTag kTag = ObjectTag::Delay;
    /// What can change while it plays; q14
    struct Parameters {
        s32 in = 0, feedback = 0, dry = 1 << 14, channelSpread = 0, lowPass = 0;
    };

    /// mostTime: ms
    DelayEffect(int mix, int channelCount, s64 mostTime);

    /// ms. It starts anew
    void SetTime(s64 time) { m_Time = time, m_IsNew = true; }
    void SetParameters(const Parameters& parameters) { m_Parameters = parameters; }
    Parameters askedParameters;
    s64 askedTime = 0;

private:
    void Apply(std::span<Frame> buffers) override;
    void OnEnabled(bool isNowEnabled) override { m_IsNew = isNowEnabled; }
    void OnChannels() override { m_IsNew = true; }
    void Start();

    Parameters m_Parameters;
    s64 m_Time = 0;
    bool m_IsNew = true;
    DelayLine<s32> m_Lines[kMostInputs];
    s32 m_Last[kMostInputs] = {};   ///< behind the low pass
};

}  // namespace nn::audio::detail
