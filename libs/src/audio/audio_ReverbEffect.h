#pragma once

#include "audio_DelayLine.h"
#include "audio_MixEffect.h"

namespace nn::audio::detail {

/// The plain reverb: the channels together into one line, ten echoes of it, and four lines that feed each other for the sound that
/// dies away. The same samples as the SDK's own (nn::audio::ApplyReverbEffect)
class ReverbEffect final : public MixEffect {
public:
    static constexpr ObjectTag kTag = ObjectTag::Reverb;
    static constexpr int kEarlyModes = 5, kLateModes = 5;
    /// q14; the times: before all of it in ms, of the decay in seconds
    struct Parameters {
        int earlyMode = 4, lateMode = 0;
        s32 early = 0, predelay = 0, late = 0, decay = 0x666, hfDecayRatio = 0x666, coloration = 0, reverb = 0, out = 0, dry = 1 << 14;
    };

    ReverbEffect(int mix, int channelCount);

    /// change(parameters)
    template <typename F>
    void Change(const F& change) {
        change(m_Parameters);
        m_IsChanged = true;
    }
    const Parameters& GetParameters() const { return m_Parameters; }

private:
    static constexpr int kTaps = 10, kLines = 4;
    struct Line {
        DelayLine delay, allPass;
        s32 allPassGain = 0, gain = 0, damping = 0, last = 0;
    };

    void Apply(std::span<Frame> buffers) override;
    void OnEnabled(bool isNowEnabled) override { m_IsNew = isNowEnabled; }
    void OnInputOutput() override { m_IsNew = true; }
    void Update();
    void UpdateLate();

    Parameters m_Parameters;
    bool m_IsNew = true, m_IsChanged = true;
    DelayLine m_Early, m_Centre;
    int m_TapDelays[kTaps] = {}, m_LateDelay = 0;
    s32 m_TapGains[kTaps] = {};
    Line m_Lines[kLines];
};

}  // namespace nn::audio::detail
