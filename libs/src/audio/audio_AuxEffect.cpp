#include "audio_AuxEffect.h"

#include <algorithm>

namespace nn::audio::detail {

AuxEffect::AuxEffect(int onMix, int channelCount, int sampleCount) : MixEffect(kTag, onMix, channelCount) {
    const size_t count = static_cast<size_t>(std::max(sampleCount, 0) / kFrameSamples * kFrameSamples);
    m_Send.samples.resize(count), m_Return.samples.resize(count);
}

int AuxEffect::GetUsedCount(int channelCount) const {
    const int frame = channelCount * kFrameSamples;
    return frame != 0 ? GetSampleCount() / frame * frame : 0;
}

void AuxEffect::OnChannels() {
    m_UsedCount = GetUsedCount(GetChannelCount());
    if (m_UsedCount == 0) return;
    const int frame = GetChannelCount() * kFrameSamples;
    for (Ring* pRing : {&m_Send, &m_Return}) pRing->rendererAt = pRing->rendererAt % m_UsedCount / frame * frame;   // (a smaller ring than before)
}

void AuxEffect::SetGameChannels(int count) {
    m_GameUsedCount = GetUsedCount(count);
    for (Ring* pRing : {&m_Send, &m_Return}) pRing->gameAt = m_GameUsedCount != 0 ? pRing->gameAt % m_GameUsedCount : 0;
}

int AuxEffect::ReadSend(std::span<s32> out) {
    if (m_GameUsedCount == 0) return 0;
    m_Send.behindCount = 0;
    const int ready = m_Send.rendererAt - m_Send.gameAt + (m_Send.rendererAt < m_Send.gameAt ? m_GameUsedCount : 0);
    const int count = static_cast<int>(std::min(static_cast<size_t>(ready), out.size()));
    for (int i = 0; i < count; ++i) {
        out[static_cast<size_t>(i)] = m_Send.samples[static_cast<size_t>(m_Send.gameAt)];
        if (++m_Send.gameAt == m_GameUsedCount) m_Send.gameAt = 0;
    }
    return count;
}

int AuxEffect::WriteReturn(std::span<const s32> in) {
    if (m_GameUsedCount == 0) return 0;
    m_Return.behindCount = 0;
    const int room = m_Return.rendererAt - m_Return.gameAt + (m_Return.rendererAt <= m_Return.gameAt ? m_GameUsedCount : 0);
    const int count = static_cast<int>(std::min(static_cast<size_t>(room), in.size()));
    for (int i = 0; i < count; ++i) {
        m_Return.samples[static_cast<size_t>(m_Return.gameAt)] = in[static_cast<size_t>(i)];
        if (++m_Return.gameAt == m_GameUsedCount) m_Return.gameAt = 0;
    }
    return count;
}

void AuxEffect::Advance(Ring* pRing, int count) const {
    if (pRing->behindCount >= m_UsedCount) pRing->lostCount += count;
    pRing->behindCount = std::min(pRing->behindCount + count, m_UsedCount);
    pRing->rendererAt = (pRing->rendererAt + count) % m_UsedCount;
}

std::string AuxEffect::GetStats() const {
    return ", a ring of " + std::to_string(m_UsedCount) + " samples, " + std::to_string(m_Send.lostCount) + " and " + std::to_string(m_Return.lostCount) + " lost";
}

void AuxEffect::Apply(std::span<Frame> buffers) {
    const int count = GetChannelCount();
    if (count == 0) return;   // (the game has not said which)
    Samples samples;
    for (int channel = 0; channel < count; ++channel) {
        Read(buffers, channel, samples);
        std::copy_n(samples, kFrameSamples, m_Send.samples.begin() + m_Send.rendererAt + channel * kFrameSamples);
    }
    for (int channel = 0; channel < count; ++channel) {
        std::copy_n(m_Return.samples.begin() + m_Return.rendererAt + channel * kFrameSamples, kFrameSamples, samples);
        Write(buffers, channel, samples);
    }
    Advance(&m_Send, count * kFrameSamples), Advance(&m_Return, count * kFrameSamples);
}

}  // namespace nn::audio::detail
