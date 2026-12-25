#include "audio_MixEffect.h"

#include <algorithm>
#include <cmath>

namespace nn::audio::detail {

MixEffect::MixEffect(ObjectTag kind, int onMix, int channelCount)
    : tag(kind), mix(onMix), m_MostChannels(std::clamp(channelCount, 0, kind == ObjectTag::Aux ? kMostBuffers : kMostInputs)), m_ChannelCount(m_MostChannels) {
    for (int i = 0; i < kMostBuffers; ++i) m_Inputs[i] = m_Outputs[i] = static_cast<s8>(i);
}

void MixEffect::Process(std::span<Frame> buffers) {
    if (m_IsEnabled) Apply(buffers);
    else ApplyDisabled(buffers);
}

void MixEffect::SetInputOutput(const s8* pInputs, const s8* pOutputs, int count) {
    m_ChannelCount = std::clamp(count, 0, m_MostChannels);
    std::copy_n(pInputs, m_ChannelCount, m_Inputs);
    std::copy_n(pOutputs, m_ChannelCount, m_Outputs);
    OnInputOutput();
}

void MixEffect::GetInputOutput(s8* pInputs, s8* pOutputs, s32* pOutCount, int count) const {
    const int given = std::clamp(count, 0, m_ChannelCount);
    std::copy_n(m_Inputs, given, pInputs);
    std::copy_n(m_Outputs, given, pOutputs);
    if (pOutCount) *pOutCount = given;
}

void MixEffect::PassThrough(std::span<Frame> buffers) const {
    for (int channel = 0; channel < m_ChannelCount; ++channel) {
        const Frame* pIn = GetInput(buffers, channel);
        Frame* pOut = GetOutput(buffers, channel);
        if (pIn && pOut && pIn != pOut) *pOut = *pIn;
    }
}

void MixEffect::Read(std::span<Frame> buffers, int channel, Samples& out) const {
    constexpr f32 kMost = 2147483000.0f;
    const Frame* pIn = GetInput(buffers, channel);
    for (int i = 0; i < kFrameSamples; ++i) {
        const f32 sample = pIn ? pIn->samples[i] * 32768.0f : 0.0f;
        out[i] = std::isnan(sample) ? 0 : static_cast<s32>(std::clamp(sample, -kMost, kMost));
    }
}

void MixEffect::Write(std::span<Frame> buffers, int channel, const Samples& in) const {
    Frame* pOut = GetOutput(buffers, channel);
    if (!pOut) return;
    for (int i = 0; i < kFrameSamples; ++i) pOut->samples[i] = static_cast<f32>(in[i]) / 32768.0f;
}

}  // namespace nn::audio::detail
