#include "audio_Reverb.h"

#include <algorithm>
#include <cmath>

namespace nn::audio::detail {

namespace {

constexpr f32 kSilentGain = -10000;   ///< mB
f32 ToGain(f32 millibels) { return millibels > kSilentGain ? std::pow(10.0f, millibels / 2000.0f) : 0.0f; }

}  // namespace

Reverb::Reverb(int onMix, int channels) : mix(onMix), channelCount(std::clamp(channels, 0, kMostChannels)) {
    for (int i = 0; i < kMostChannels; ++i) inputs[i] = outputs[i] = static_cast<s8>(i);
}

void Reverb::Process(std::span<Frame> buffers) {
    if (!isEnabled || channelCount == 0) return;
    const auto find = [&](s8 index) { return index >= 0 && static_cast<size_t>(index) < buffers.size() ? buffers[static_cast<size_t>(index)].samples : nullptr; };

    constexpr int kLateLengths[4] = {1559, 1617, 1491, 1422};
    const f32 density = parameters.density > 0 ? parameters.density / 100.0f : 1.0f;
    for (int i = 0; i < 4; ++i) {
        m_LateLength[i] = std::clamp(static_cast<int>(static_cast<f32>(kLateLengths[i]) * (0.6f + 0.4f * density)), 64, kLineSamples - 1);
        if (m_LateAt[i] >= m_LateLength[i]) m_LateAt[i] = 0;
    }
    // The damping: a one-pole low pass whose cutoff falls with the high frequencies' decay ratio
    const f32 decay = parameters.decayNs > 0 ? static_cast<f32>(parameters.decayNs) / 1e9f : 1.5f;
    const f32 hfRatio = parameters.hfDecayRatio > 0.05f ? parameters.hfDecayRatio : 0.5f;
    const f32 hfReference = parameters.hfReference > 0 ? parameters.hfReference : 5000.0f;
    const f32 cutoff = std::min(hfReference * (0.5f + hfRatio), 20000.0f);
    const f32 damping = std::exp(-2.0f * 3.14159265f * cutoff / static_cast<f32>(kSampleRate));
    const f32 room = ToGain(parameters.room), reflections = ToGain(parameters.reflections), late = ToGain(parameters.reverb);
    // (the game's times are any 64 bits: cut before they become indices)
    const f64 firstDelay = static_cast<f64>(parameters.reflectionDelayNs) * kSampleRate / 1e9, secondDelay = static_cast<f64>(parameters.lateDelayNs) * kSampleRate / 1e9;
    const int reflectionDelay = firstDelay > 0 ? (firstDelay < kDelaySamples / 2 - 1 ? static_cast<int>(firstDelay) : kDelaySamples / 2 - 1) : 0;
    const f64 lateSum = reflectionDelay + (secondDelay > 0 ? secondDelay : 0);
    const int lateDelay = lateSum < kDelaySamples - 1 ? static_cast<int>(lateSum) : kDelaySamples - 1;
    f32 feedback[4];
    for (int i = 0; i < 4; ++i) feedback[i] = std::pow(10.0f, -3.0f * static_cast<f32>(m_LateLength[i]) / (static_cast<f32>(kSampleRate) * decay));
    const f32 diffusion = parameters.diffusion > 0 ? std::min(parameters.diffusion / 100.0f, 1.0f) : 1.0f;

    constexpr int kTaps[6] = {113, 397, 709, 1013, 1301, 1663};
    constexpr f32 kTapGains[6] = {0.84f, -0.71f, 0.62f, -0.52f, 0.43f, -0.35f};
    f32* pDelay = m_pLines->delay;
    for (int at = 0; at < kFrameSamples; ++at) {
        f32 in = 0;
        for (int channel = 0; channel < channelCount; ++channel) {
            if (const f32* pIn = find(inputs[channel])) in += pIn[at];
        }
        in /= static_cast<f32>(channelCount);
        if (!std::isfinite(in)) in = 0;   // (it would stay in the feedback for good)
        pDelay[m_DelayAt] = in;
        f32 early = 0;
        for (int i = 0; i < 6; ++i) early += kTapGains[i] * pDelay[(m_DelayAt - reflectionDelay - kTaps[i] + 2 * kDelaySamples) % kDelaySamples];
        early *= 0.4f;
        const f32 intoLate = pDelay[(m_DelayAt - lateDelay + kDelaySamples) % kDelaySamples];
        m_DelayAt = (m_DelayAt + 1) % kDelaySamples;

        f32 o[4];
        for (int i = 0; i < 4; ++i) o[i] = m_pLines->late[i][m_LateAt[i]];
        const f32 mixed[4] = {(o[0] + o[1] + o[2] + o[3]) * 0.5f, (o[0] - o[1] + o[2] - o[3]) * 0.5f, (o[0] + o[1] - o[2] - o[3]) * 0.5f,
                              (o[0] - o[1] - o[2] + o[3]) * 0.5f};
        for (int i = 0; i < 4; ++i) {
            const f32 value = diffusion * mixed[i] + (1.0f - diffusion) * o[i];
            m_Damped[i] = value * (1.0f - damping) + m_Damped[i] * damping;
            m_pLines->late[i][m_LateAt[i]] = intoLate * 0.5f + m_Damped[i] * feedback[i];
            m_LateAt[i] = (m_LateAt[i] + 1) % m_LateLength[i];
        }
        for (int channel = 0; channel < channelCount; ++channel) {
            const f32* pIn = find(inputs[channel]);
            f32* pOut = find(outputs[channel]);
            if (!pOut) continue;
            const f32 dry = pIn ? pIn[at] : 0.0f, sign = (channel & 1) != 0 ? -1.0f : 1.0f;
            const f32 tail = sign * o[channel % 4] + o[(channel + 1) % 4] * 0.5f;
            pOut[at] = parameters.dry * dry + room * (reflections * early * sign + late * tail * 0.7f);
        }
    }
}

}  // namespace nn::audio::detail
