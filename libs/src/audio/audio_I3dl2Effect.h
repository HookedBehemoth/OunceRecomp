#pragma once

#include <algorithm>
#include <iterator>
#include <memory>
#include <span>

#include "audio_MixEffect.h"

namespace nn::audio::detail {

/// The I3DL2 reverb's processing, a small feedback delay network: a line of delay before feeds taps, the early reflections, and then
/// four late lines (Hadamard feedback, damped by the high frequencies' decay ratio). wet = room gain x (reflections + late), out = dry
/// gain x in + wet. The SDK's is another: only the parameters are its
class I3dl2ReverbEffect final : public MixEffect {
public:
    static constexpr ObjectTag kTag = ObjectTag::I3dl2Reverb;
    struct Parameters {
        f32 room = -1000, roomHf = -100, reflections = -2602, reverb = 200;   ///< mB
        f32 hfDecayRatio = 0.83f;
        f32 diffusion = 100, density = 100;   ///< %
        f32 hfReference = 5000;               ///< Hz
        f32 dry = 1;
        s64 decayNs = 1490000000, reflectionDelayNs = 7000000, lateDelayNs = 11000000;
    };

    I3dl2ReverbEffect(int mix, int channelCount) : MixEffect(kTag, mix, channelCount) {}

    void SetParameters(const Parameters& parameters) { m_Parameters = parameters; }
    Parameters askedParameters;

private:
    void Apply(std::span<Frame> buffers) override;
    void OnEnabled(bool isNowEnabled) override {
        if (isNowEnabled) Start();
    }
    void OnChannels() override { Start(); }
    void Start() { *m_pLines = {}, std::fill(std::begin(m_Damped), std::end(m_Damped), 0.0f); }

    static constexpr int kDelaySamples = kSampleRate / 2;
    static constexpr int kLineSamples = 4096;
    struct Lines {
        f32 delay[kDelaySamples];
        f32 late[4][kLineSamples];
    };

    std::unique_ptr<Lines> m_pLines = std::make_unique<Lines>();
    Parameters m_Parameters;
    int m_DelayAt = 0;
    int m_LateAt[4] = {}, m_LateLength[4] = {};
    f32 m_Damped[4] = {};
};

}  // namespace nn::audio::detail
