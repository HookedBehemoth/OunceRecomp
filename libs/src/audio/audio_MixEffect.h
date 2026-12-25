#pragma once

#include <cstddef>
#include <span>
#include <string>

#include "audio_Frame.h"
#include "nn/audio/audio_Types.h"

namespace nn::audio::detail {

/// An effect on a mix: samples of some of its buffers through a process into some of its buffers. On from the start, as the SDK's.
///
/// What the game sets waits for its next update, as all of the graph does. `asked` has it until then and answers the game
class MixEffect {
public:
    static constexpr int kMostInputs = 6;   ///< of all but the aux, which takes a whole mix

    /// The mix's buffers that it takes and gives, in the order of its channels
    struct Channels {
        int count = 0;
        s8 inputs[kMostBuffers] = {}, outputs[kMostBuffers] = {};
    };

    /// channelCount: the most
    MixEffect(ObjectTag tag, int mix, int channelCount);
    virtual ~MixEffect() = default;
    MixEffect(const MixEffect&) = delete;
    MixEffect& operator=(const MixEffect&) = delete;

    /// The mix's buffers, changed in place
    void Process(std::span<Frame> buffers);

    /// At most as many as it was made for
    Channels MakeChannels(const s8* pInputs, const s8* pOutputs, int count) const;
    void SetChannels(const Channels& channels) { m_Channels = channels, OnChannels(); }
    void SetEnabled(bool isNowEnabled) { m_IsEnabled = isNowEnabled, m_HasPassedOff = false, OnEnabled(isNowEnabled); }
    bool IsEnabled() const { return m_IsEnabled; }
    /// log.audio_stats: more of what it does, if there is more
    virtual std::string GetStats() const { return ""; }

    /// An update of the game's: what the renderer has done with it by now
    void Publish(bool isRendererRunning) { m_IsFree = m_HasPassedOff || !isRendererRunning || mix < 0; }
    /// The game may take it away: it is off, and the renderer knows
    bool IsRemovable() const { return !asked.isEnabled && m_IsFree; }

    const ObjectTag tag;
    int mix;   ///< -1: it is gone
    struct Asked {
        bool isEnabled = true;
        Channels channels;
    } asked;

protected:
    /// Its process, on
    virtual void Apply(std::span<Frame> buffers) = 0;
    /// Set to that, which it may have been: on, it starts anew
    virtual void OnEnabled(bool isNowEnabled) = 0;
    /// It starts anew
    virtual void OnChannels() = 0;

    /// The inputs to the outputs as they are; so too while it is off
    void PassThrough(std::span<Frame> buffers) const;
    int GetChannelCount() const { return m_Channels.count; }
    Frame& GetInput(std::span<Frame> buffers, int channel) const { return buffers[static_cast<std::size_t>(m_Channels.inputs[channel])]; }
    Frame& GetOutput(std::span<Frame> buffers, int channel) const { return buffers[static_cast<std::size_t>(m_Channels.outputs[channel])]; }

    // The console's mixes are whole numbers, 16 bits at full scale: the samples as those, and back
    using Samples = s32[kFrameSamples];
    void Read(std::span<Frame> buffers, int channel, Samples& out) const;
    void Write(std::span<Frame> buffers, int channel, const Samples& in) const;

private:
    const int m_MostChannels;
    Channels m_Channels;
    bool m_IsEnabled = true;
    bool m_HasPassedOff = false;   ///< a frame has gone by while it was off
    bool m_IsFree = true;          ///< (a new one, that the renderer has not had)
};

}  // namespace nn::audio::detail
