#include "audio_VoiceSource.h"

#include <algorithm>
#include <iterator>

#include "host/host_Log.h"
#include "nn/audio/audio_Device.h"

namespace nn::audio::detail {

namespace {

/// The samples of all channels at `at`
template <typename T>
const T* Get(const WaveBuffer& buffer, s64 at, int channelCount) {
    return reinterpret_cast<const T*>(buffer.pBuffer) + at * channelCount;
}
/// 8 bytes for 14 samples: the coefficients' index and the scale's exponent, then a sample a nibble, the high one first
struct AdpcmBlock {
    static constexpr int kSamples = 14;
    u8 header;
    u8 samples[7];
};

}  // namespace

void VoiceSource::Reset(SampleFormat format, int channelCount, const AdpcmParameter* pParameter) {
    *this = {};
    m_Format = format, m_ChannelCount = channelCount;
    if (pParameter) std::copy(std::begin(pParameter->coefficients), std::end(pParameter->coefficients), m_Coefficients);
}

void VoiceSource::Append(const WaveBuffer* pOwner, const WaveBuffer& buffer) {
    const bool isAdpcm = m_Format == SampleFormat::Adpcm;
    const u64 size = isAdpcm ? static_cast<u64>((buffer.end + AdpcmBlock::kSamples - 1) / AdpcmBlock::kSamples) + static_cast<u64>(buffer.end + 1) / 2
                             : static_cast<u64>(buffer.end) * static_cast<u64>(m_ChannelCount) * GetSampleByteSize(m_Format);
    const bool isRefused = buffer.start < 0 || buffer.end < 0 || size > buffer.size;
    if (isRefused) {
        host::Log("nn::audio: a wave buffer of %llu bytes, format %d, %d channels, with the samples %d to %d is refused", static_cast<unsigned long long>(buffer.size),
                  static_cast<int>(m_Format), m_ChannelCount, buffer.start, buffer.end);
    }
    m_Waiting[m_WaitingCount++] = {pOwner, buffer, isRefused};
}

void VoiceSource::Release(const WaveBuffer* pOwner) { m_Released[m_ReleasedCount++] = pOwner; }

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
    const AdpcmBlock* pBlock = Get<AdpcmBlock>(buffer, at / AdpcmBlock::kSamples, 1);
    const u8 pair = pBlock->samples[at % AdpcmBlock::kSamples / 2];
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
        for (int channel = 0; channel < m_ChannelCount; ++channel) out[channel] = static_cast<f32>(pSamples[channel]) * scale;
    };
    switch (m_Format) {
    case SampleFormat::PcmInt8: read(Get<s8>(buffer, at, m_ChannelCount), 1.0f / 128.0f); break;
    case SampleFormat::PcmInt16: read(Get<s16>(buffer, at, m_ChannelCount), 1.0f / 32768.0f); break;
    case SampleFormat::PcmFloat: read(Get<f32>(buffer, at, m_ChannelCount), 1.0f); break;
    case SampleFormat::Adpcm: out[0] = static_cast<f32>(ReadAdpcm(buffer, at)) * (1.0f / 32768.0f); break;
    case SampleFormat::PcmInt24:
    case SampleFormat::PcmInt32:
    case SampleFormat::Invalid: host::Fatal("nn::audio: a voice of format %d, which the host does not play", static_cast<int>(m_Format));
    }
}

bool VoiceSource::Read(f32 (*pOut)[kMostChannels]) {
    for (int tries = 0; tries <= kMostWaiting && m_WaitingCount != 0; ++tries) {
        const WaveBuffer& buffer = m_Waiting[0].buffer;
        if (m_Waiting[0].isRefused) break;
        if (!m_IsBegun) {
            m_IsBegun = true;
            m_At = buffer.start;
            if (m_Format == SampleFormat::Adpcm) {
                if (buffer.pContext) m_History[0] = buffer.pContext->history[0], m_History[1] = buffer.pContext->history[1];
                for (s64 at = buffer.start / AdpcmBlock::kSamples * AdpcmBlock::kSamples; at < buffer.start; ++at) ReadAdpcm(buffer, at);   // (it starts within a block)
            }
        }
        if (m_At < buffer.end) {
            ReadSample(buffer, m_At, *pOut);
            ++m_At, ++m_PlayedCount;
            return true;
        }
        m_IsBegun = false;
        if (buffer.isLooped) {
            if (buffer.end <= buffer.start) break;   // (silence)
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
