#pragma once

#include <vector>

#include "audio_MixEffect.h"

namespace nn::audio::detail {

/// Some of a mix's buffers to the game, which has them back changed. Two rings of whole frames, in each the channels one after
/// another: the renderer writes the one and plays the other as it goes round, whatever the game has read or written by then. So the
/// game's sound is late by the ring's length, and a game that is behind is heard as the ring's old samples, as on the console
class AuxEffect final : public MixEffect {
public:
    static constexpr ObjectTag kTag = ObjectTag::Aux;

    /// sampleCount: of all channels, the most that a ring can hold
    AuxEffect(int mix, int channelCount, int sampleCount);

    int GetSampleCount() const { return static_cast<int>(m_Send.samples.size()); }
    // The game's side, which acts at once: it is the memory that both have
    void SetGameChannels(int count);
    void RewindGame() { m_Send.gameAt = m_Return.gameAt = m_Send.behindCount = m_Return.behindCount = 0; }
    /// How many it was
    int ReadSend(std::span<s32> out);
    int WriteReturn(std::span<const s32> in);
    std::string GetStats() const override;

private:
    struct Ring {
        std::vector<s32> samples;
        int gameAt = 0, rendererAt = 0;
        int behindCount = 0;      ///< what the renderer has gone through since the game's last call
        s64 lostCount = 0;        ///< of that, what went past the ring's length
    };

    void Apply(std::span<Frame> buffers) override;
    void OnEnabled(bool isNowEnabled) override {
        if (!isNowEnabled) m_Send.rendererAt = m_Return.rendererAt = 0;
    }
    void OnChannels() override;

    void Advance(Ring* pRing, int count) const;
    /// Of a ring: whole frames of all channels
    int GetUsedCount(int channelCount) const;

    int m_UsedCount = 0, m_GameUsedCount = 0;   ///< (the game's is ahead until the update)
    Ring m_Send, m_Return;
};

}  // namespace nn::audio::detail
