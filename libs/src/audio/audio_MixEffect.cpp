#include "audio_MixEffect.h"

#include <algorithm>

namespace nn::audio::detail {

MixEffect::MixEffect(ObjectTag kind, int onMix, int channelCount)
    : tag(kind), mix(onMix), m_MostChannels(channelCount) {
    // The mix's first ones until the game says which; the aux and the filter have none until then, and the mix goes through as it is
    if (kind != ObjectTag::Aux && kind != ObjectTag::BiquadFilter) m_Channels.count = channelCount;
    for (int i = 0; i < kMostBuffers; ++i) m_Channels.inputs[i] = m_Channels.outputs[i] = static_cast<s8>(i);
    asked.channels = m_Channels;
}

void MixEffect::Process(std::span<Frame> buffers) {
    m_HasPassedOff = !m_IsEnabled;
    if (m_IsEnabled) Apply(buffers);
    else PassThrough(buffers);
}

MixEffect::Channels MixEffect::MakeChannels(const s8* pInputs, const s8* pOutputs, int count) const {
    Channels channels{.count = std::min(count, m_MostChannels)};
    std::copy_n(pInputs, channels.count, channels.inputs);
    std::copy_n(pOutputs, channels.count, channels.outputs);
    return channels;
}

void MixEffect::PassThrough(std::span<Frame> buffers) const {
    for (int channel = 0; channel < GetChannelCount(); ++channel) GetOutput(buffers, channel) = GetInput(buffers, channel);
}

void MixEffect::Read(std::span<Frame> buffers, int channel, Samples& out) const {
    const Frame& in = GetInput(buffers, channel);
    for (int i = 0; i < kFrameSamples; ++i) out[i] = static_cast<s32>(in.samples[i] * 32768.0f);
}

void MixEffect::Write(std::span<Frame> buffers, int channel, const Samples& in) const {
    Frame& out = GetOutput(buffers, channel);
    for (int i = 0; i < kFrameSamples; ++i) out.samples[i] = static_cast<f32>(in[i]) / 32768.0f;
}

}  // namespace nn::audio::detail
