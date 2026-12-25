#include "audio_DelayEffect.h"

#include "audio_FixedPoint.h"

namespace nn::audio::detail {

namespace {

constexpr s64 kMostTime = 10000;   ///< ms (the game's are far below: a size from it that has no end would take the PC's memory)
int GetSamples(s64 time) { return static_cast<int>(std::clamp<s64>(time, 0, kMostTime) * kSampleRate / 1000); }

/// The two channels that a channel takes its spread from: front left, right, centre, low, rear left, right. None: its own only
struct Neighbours {
    int first, second;
};
constexpr Neighbours kNone = {-1, -1};
constexpr Neighbours kMono[] = {kNone}, kStereo[] = {{1, -1}, {0, -1}}, kQuad[] = {{1, 2}, {0, 3}, {0, 3}, {1, 2}},
                     kSurround[] = {{2, 4}, {2, 5}, {0, 1}, kNone, {0, 5}, {1, 4}};
const Neighbours* GetNeighbours(int channelCount) {
    switch (channelCount) {
        case 1: return kMono;
        case 2: return kStereo;
        case 4: return kQuad;
        case 6: return kSurround;
        default: return nullptr;
    }
}

}  // namespace

DelayEffect::DelayEffect(int onMix, int channelCount, s64 mostTime) : MixEffect(kTag, onMix, channelCount) {
    for (int i = 0; i < std::min(channelCount, kMostInputs); ++i) m_Lines[i] = DelayLine<s32>(GetSamples(mostTime));
}

void DelayEffect::Start() {
    m_IsNew = false;
    for (int i = 0; i < GetChannelCount(); ++i) {
        m_Lines[i].Clear();
        m_Lines[i].SetLength(GetSamples(m_Time));
        m_Last[i] = 0;
    }
}

void DelayEffect::Apply(std::span<Frame> buffers) {
    using q14::Multiply;
    if (m_IsNew) Start();
    const int count = GetChannelCount();
    const Neighbours* pNeighbours = GetNeighbours(count);
    if (!pNeighbours) return PassThrough(buffers);

    // (just below 1: an echo that ends)
    const s32 feedback = Multiply(m_Parameters.feedback, 0x3eb8), own = Multiply(feedback, q14::kOne - m_Parameters.channelSpread);
    const s32 spread = Multiply(feedback, count >= 4 ? m_Parameters.channelSpread >> 1 : m_Parameters.channelSpread);
    const s32 lowPass = Multiply(m_Parameters.lowPass, 0x3ccc), through = q14::kOne - lowPass;

    Samples samples[kMostInputs];
    for (int channel = 0; channel < count; ++channel) Read(buffers, channel, samples[channel]);
    for (int i = 0; i < kFrameSamples; ++i) {
        s32 delayed[kMostInputs];
        for (int channel = 0; channel < count; ++channel) delayed[channel] = m_Lines[channel].Read();
        for (int channel = 0; channel < count; ++channel) {
            const s64 in = static_cast<s64>(samples[channel][i]) << 6;
            const Neighbours from = pNeighbours[channel];
            s64 into = Multiply(m_Parameters.in, in);
            if (from.first < 0) into += Multiply(delayed[channel], m_Parameters.feedback);
            else into += Multiply(delayed[channel], own) + static_cast<s64>(Multiply(static_cast<s64>(delayed[from.first]) + (from.second < 0 ? 0 : delayed[from.second]), spread));
            m_Last[channel] = static_cast<s32>(static_cast<s64>(Multiply(into, through)) + Multiply(m_Last[channel], lowPass));
            m_Lines[channel].Write(m_Last[channel]);
            samples[channel][i] = static_cast<s32>((static_cast<s64>(Multiply(in, m_Parameters.dry)) + delayed[channel]) >> 6);
        }
    }
    for (int channel = 0; channel < count; ++channel) Write(buffers, channel, samples[channel]);
}

}  // namespace nn::audio::detail
