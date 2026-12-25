#include "audio_VoiceSource.h"

#include <algorithm>
#include <iterator>

namespace nn::audio::detail {

namespace {

/// The samples of all channels at `at` (null: past the buffer's end)
template <typename T>
const T* Find(const WaveBuffer& buffer, s64 at, int channelCount) {
    const u64 size = static_cast<u64>(channelCount) * sizeof(T);
    if (at < 0 || !buffer.pBuffer || static_cast<u64>(at) >= buffer.size / size) return nullptr;
    return reinterpret_cast<const T*>(buffer.pBuffer + static_cast<u64>(at) * size);
}

}  // namespace

void VoiceSource::Reset(SampleFormat format, int channelCount, const AdpcmParameter* pParameter) {
    *this = {};
    m_Format = format, m_ChannelCount = channelCount;
    if (pParameter) std::copy(std::begin(pParameter->coefficients), std::end(pParameter->coefficients), m_Coefficients);
}

void VoiceSource::Append(const WaveBuffer* pOwner, const WaveBuffer& buffer) {
    if (m_WaitingCount == kMostWaiting) return Release(pOwner);
    m_Waiting[m_WaitingCount++] = {pOwner, buffer};
}

void VoiceSource::Release(const WaveBuffer* pOwner) {
    if (m_ReleasedCount == kMostReleased) {   // (the game does not ask: the oldest is forgotten)
        std::move(m_Released + 1, std::end(m_Released), m_Released);
        --m_ReleasedCount;
        m_PublishedCount = std::max(m_PublishedCount - 1, 0);
    }
    m_Released[m_ReleasedCount++] = pOwner;
}

const WaveBuffer* VoiceSource::TakeReleased() {
    if (m_PublishedCount == 0) return nullptr;
    const WaveBuffer* pOwner = m_Released[0];
    std::move(m_Released + 1, m_Released + m_ReleasedCount, m_Released);
    --m_ReleasedCount, --m_PublishedCount;
    return pOwner;
}

void VoiceSource::Stop() {
    for (int i = 0; i < m_WaitingCount; ++i) Release(m_Waiting[i].pOwner);
    m_WaitingCount = 0;
    m_IsBegun = false;
    m_History[0] = m_History[1] = 0;
}

s16 VoiceSource::ReadAdpcm(const WaveBuffer& buffer, s64 at) {
    // 8 bytes for 14 samples: the coefficients' index and the scale's exponent, then a sample a nibble, the high one first
    struct Block {
        u8 header;
        u8 samples[7];
    };
    const Block* pBlock = Find<Block>(buffer, at / 14, 1);
    if (!pBlock) return 0;
    const u8 pair = pBlock->samples[at % 14 / 2];
    int value = (at & 1) != 0 ? pair & 0xF : pair >> 4;
    if (value >= 8) value -= 16;
    const s16* pCoefficients = &m_Coefficients[(pBlock->header >> 4 & 7) * 2];
    const s32 sample = std::clamp((((value * (1 << (pBlock->header & 0xF))) << 11) + pCoefficients[0] * m_History[0] + pCoefficients[1] * m_History[1] + 1024) >> 11, -32768, 32767);
    m_History[1] = m_History[0], m_History[0] = sample;
    return static_cast<s16>(sample);
}

void VoiceSource::ReadSample(const WaveBuffer& buffer, s64 at, f32 (&out)[kMostChannels]) {
    std::fill(std::begin(out), std::end(out), 0.0f);
    const auto read = [&]<typename T>(const T* pSamples, f32 scale) {
        for (int channel = 0; pSamples && channel < m_ChannelCount; ++channel) out[channel] = static_cast<f32>(pSamples[channel]) * scale;
    };
    switch (m_Format) {
    case SampleFormat::PcmInt8: read(Find<s8>(buffer, at, m_ChannelCount), 1.0f / 128.0f); break;
    case SampleFormat::PcmInt16: read(Find<s16>(buffer, at, m_ChannelCount), 1.0f / 32768.0f); break;
    case SampleFormat::PcmFloat: read(Find<f32>(buffer, at, m_ChannelCount), 1.0f); break;
    case SampleFormat::Adpcm: out[0] = static_cast<f32>(ReadAdpcm(buffer, at)) * (1.0f / 32768.0f); break;
    case SampleFormat::PcmInt24:
    case SampleFormat::PcmInt32:
    case SampleFormat::Invalid: break;
    }
}

bool VoiceSource::Read(f32 (*pOut)[kMostChannels]) {
    for (int tries = 0; tries <= kMostWaiting && m_WaitingCount != 0; ++tries) {
        const WaveBuffer& buffer = m_Waiting[0].buffer;
        if (!m_IsBegun) {
            m_IsBegun = true;
            m_At = buffer.start;
            if (m_Format == SampleFormat::Adpcm) {
                if (buffer.pContext) m_History[0] = buffer.pContext->history[0], m_History[1] = buffer.pContext->history[1];
                for (s64 at = buffer.start / 14 * 14; at < buffer.start; ++at) ReadAdpcm(buffer, at);   // (it starts within a block)
            }
        }
        if (m_At < buffer.end) {
            ReadSample(buffer, m_At, *pOut);
            ++m_At, ++m_PlayedCount;
            return true;
        }
        m_IsBegun = false;
        if (buffer.isLooped) {
            if (buffer.end <= buffer.start) break;
            continue;
        }
        Release(m_Waiting[0].pOwner);
        std::move(m_Waiting + 1, m_Waiting + m_WaitingCount, m_Waiting);
        --m_WaitingCount;
    }
    std::fill(std::begin(*pOut), std::end(*pOut), 0.0f);
    return false;
}

}  // namespace nn::audio::detail
