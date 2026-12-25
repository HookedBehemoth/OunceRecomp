#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

#include "audio_DelayLine.h"
#include "audio_MixEffect.h"

namespace nn::audio::detail {

/// The I3DL2 reverb: the channels together through a low pass into one line, twenty echoes of it (the reflections), and four lines
/// that feed each other for the sound that dies away, each through a filter and two all-passes. The same samples as the SDK's own
/// (nn::audio::ApplyI3dl2ReverbEffect), whose order of operations it keeps, with a product and a sum as one (fma) where it has that: another order rounds otherwise
class I3dl2ReverbEffect final : public MixEffect {
public:
    static constexpr ObjectTag kTag = ObjectTag::I3dl2Reverb;
    /// What the SDK starts with
    struct Parameters {
        f32 room = -1045, roomHf = -1000, reflections = -310, reverb = -602;   ///< mB
        f32 decay = 1, reflectionDelay = 0.0046f, lateDelay = 0.012f;          ///< s
        f32 hfDecayRatio = 0.2f;
        f32 diffusion = 100, density = 61;                                     ///< %
        f32 hfReference = 5000;                                                ///< Hz
        f32 dry = 0.24f;
    };

    I3dl2ReverbEffect(int mix, int channelCount);

    void SetParameters(const Parameters& parameters) { m_Parameters = parameters, m_IsChanged = true; }
    Parameters askedParameters;

private:
    static constexpr int kTaps = 20, kLines = 4;

    /// What it gives out was taken in so many samples before. A change of that keeps what is on the way
    class Way {
    public:
        explicit Way(int samples = 0) : m_Samples(static_cast<size_t>(samples) + 1), m_Delay(samples), m_WriteAt(samples) {}
        void Clear() { std::fill(m_Samples.begin(), m_Samples.end(), 0.0f); }
        /// Up to what it was made with; more changes nothing
        void SetDelay(int samples);
        int GetDelay() const { return m_Delay; }
        f32 Read() { return m_Samples[Advance(&m_ReadAt)]; }
        void Write(f32 sample) { m_Samples[Advance(&m_WriteAt)] = sample; }

    private:
        size_t Advance(int* pAt) const {
            const size_t at = static_cast<size_t>(*pAt);
            *pAt = at + 1 == m_Samples.size() ? 0 : *pAt + 1;
            return at;
        }
        std::vector<f32> m_Samples;
        int m_Delay, m_ReadAt = 0, m_WriteAt;
    };
    struct Line {
        Way delay, allPasses[2];
        f32 in = 0, lastIn = 0, lastOut = 0;   ///< the filter's factors
        f32 state = 0;                         ///< the last sample's part of the next

        f32 Filter(f32 sample);
        /// What it feeds back into itself, and what is heard
        f32 Diffuse(f32 sample, f32 gain);
    };

    void Apply(std::span<Frame> buffers) override;
    void OnEnabled(bool isNowEnabled) override { m_IsNew = isNowEnabled; }
    void OnChannels() override { m_IsNew = true; }
    void Update();
    void UpdateLowPass();
    void UpdateLine(int index);
    void Clear();
    void ApplyTo(int count, const s32 (&in)[kMostInputs], s32 (&out)[kMostInputs]);

    Parameters m_Parameters;
    bool m_IsNew = true, m_IsChanged = true;
    f32 m_LowPassIn = 1, m_LowPassLast = 0, m_Damped = 0;
    DelayLine<f32> m_Early;
    int m_TapDelays[kTaps] = {}, m_LateDelay = 0;   ///< behind the sample that was written last
    f32 m_EarlyGain = 0, m_LateGain = 0, m_AllPassGain = 0;
    Line m_Lines[kLines];
    Way m_Centre;
};

}  // namespace nn::audio::detail
