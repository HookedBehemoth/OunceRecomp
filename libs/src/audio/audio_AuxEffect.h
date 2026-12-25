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
    // The game's side; how many it was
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
    void ApplyDisabled(std::span<Frame> buffers) override;
    void OnEnabled(bool) override { m_Send.gameAt = m_Return.gameAt = 0; }
    void OnInputOutput() override;

    void Advance(Ring* pRing, int count) const;

    int m_UsedCount = 0;   ///< of each ring: whole frames of all channels
    Ring m_Send, m_Return;
};

}  // namespace nn::audio::detail
