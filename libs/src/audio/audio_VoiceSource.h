#pragma once

#include <vector>

#include "audio_Frame.h"
#include "nn/audio/audio_Voice.h"

namespace nn::audio::detail {

/// A voice's sound: the wave buffers that wait, decoded one sample of all channels after another
class VoiceSource {
public:
    static constexpr int kMostWaiting = 4;   ///< the SDK's

    /// At rest, without a buffer
    void Reset(SampleFormat format, int channelCount, const AdpcmParameter* pParameter);
    void Append(const WaveBuffer* pOwner, const WaveBuffer& buffer);
    /// All that waits is released, and what follows begins without a past
    void Stop();
    /// The next sample of each channel; false: no buffer has one, *pOut is silence
    bool Read(f32 (*pOut)[kMostChannels]);

    /// What was released since the last call is the game's from here on
    void PublishReleased() { m_PublishedCount = m_ReleasedCount; }
    const WaveBuffer* TakeReleased();
    /// Those that wait or play, and those released that the game was not told of
    int GetCount() const { return m_WaitingCount + m_ReleasedCount - m_PublishedCount; }
    /// Those too that were released and that the game has not taken: what Append has room for
    int GetHeldCount() const { return m_WaitingCount + m_ReleasedCount; }
    int GetWaitingCount() const { return m_WaitingCount; }
    s64 GetPlayedCount() const { return m_PlayedCount; }

private:
    struct Waiting {
        const WaveBuffer* pOwner;   ///< its name for the game, which fills one again and again
        WaveBuffer buffer;
        bool isRefused;   ///< it ends past its memory: the voice is silent from it on, until it is stopped, as the SDK's
    };

    void Release(const WaveBuffer* pOwner);
    void ReadSample(const WaveBuffer& buffer, s64 at, f32 (&out)[kMostChannels]);
    /// Its samples have to be read in order
    s16 ReadAdpcm(const WaveBuffer& buffer, s64 at);

    SampleFormat m_Format = SampleFormat::Invalid;
    int m_ChannelCount = 1;
    s16 m_Coefficients[16] = {};
    Waiting m_Waiting[kMostWaiting] = {};   ///< the oldest first: the one that plays
    int m_WaitingCount = 0;
    bool m_IsBegun = false;   ///< the first one
    s64 m_At = 0;             ///< the sample in it
    s64 m_PlayedCount = 0;
    s32 m_History[2] = {};    ///< (Adpcm) the last two samples
    const WaveBuffer* m_Released[kMostWaiting] = {};
    int m_ReleasedCount = 0, m_PublishedCount = 0;
};

}  // namespace nn::audio::detail
