#pragma once

#include <memory>
#include <span>

#include "audio_Frame.h"

namespace nn::audio::detail {

/// The I3DL2 reverb's processing, a small feedback delay network: a line of delay before feeds taps, the early reflections, and then
/// four late lines (Hadamard feedback, damped by the high frequencies' decay ratio). wet = room gain x (reflections + late), out = dry
/// gain x in + wet. The SDK's is another: only the parameters are its
class Reverb {
public:
    struct Parameters {
        f32 room = -1000, roomHf = -100, reflections = -2602, reverb = 200;   ///< mB
        f32 hfDecayRatio = 0.83f;
        f32 diffusion = 100, density = 100;   ///< %
        f32 hfReference = 5000;               ///< Hz
        f32 dry = 1;
        s64 decayNs = 1490000000, reflectionDelayNs = 7000000, lateDelayNs = 11000000;
    };

    explicit Reverb(int mix, int channelCount);

    /// The mix's buffers, changed in place
    void Process(std::span<Frame> buffers);

    int mix;
    bool isEnabled = false;
    Parameters parameters;
    int channelCount;
    s8 inputs[kMostChannels], outputs[kMostChannels];   ///< of the mix's buffers

private:
    static constexpr int kDelaySamples = kSampleRate / 2;
    static constexpr int kLineSamples = 4096;
    struct Lines {
        f32 delay[kDelaySamples];
        f32 late[4][kLineSamples];
    };

    std::unique_ptr<Lines> m_pLines = std::make_unique<Lines>();
    int m_DelayAt = 0;
    int m_LateAt[4] = {}, m_LateLength[4] = {};
    f32 m_Damped[4] = {};
};

}  // namespace nn::audio::detail
