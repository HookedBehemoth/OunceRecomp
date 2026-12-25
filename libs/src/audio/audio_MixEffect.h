#pragma once

#include <cstddef>
#include <span>
#include <string>

#include "audio_Frame.h"
#include "nn/audio/audio_Types.h"

namespace nn::audio::detail {

/// An effect on a mix: samples of some of its buffers through a process into some of its buffers. On from the start, as the SDK's
class MixEffect {
public:
    static constexpr int kMostInputs = 6;   ///< of all but the aux, which takes a whole mix

    MixEffect(ObjectTag tag, int mix, int channelCount);
    virtual ~MixEffect() = default;
    MixEffect(const MixEffect&) = delete;
    MixEffect& operator=(const MixEffect&) = delete;

    /// The mix's buffers, changed in place
    void Process(std::span<Frame> buffers);

    /// At most as many as it was made for
    void SetInputOutput(const s8* pInputs, const s8* pOutputs, int count);
    void GetInputOutput(s8* pInputs, s8* pOutputs, s32* pOutCount, int count) const;
    void SetEnabled(bool isNowEnabled) { m_IsEnabled = isNowEnabled, OnEnabled(isNowEnabled); }
    bool IsEnabled() const { return m_IsEnabled; }
    /// log.audio_stats: more of what it does, if there is more
    virtual std::string GetStats() const { return ""; }

    const ObjectTag tag;
    int mix;   ///< -1: it is gone

protected:
    /// Its process, on
    virtual void Apply(std::span<Frame> buffers) = 0;
    /// Off, the inputs go to the outputs as they are
    virtual void ApplyDisabled(std::span<Frame> buffers) { PassThrough(buffers); }
    /// Set to that, which it may have been: on, it starts anew
    virtual void OnEnabled(bool isNowEnabled) = 0;
    /// It starts anew
    virtual void OnInputOutput() = 0;

    void PassThrough(std::span<Frame> buffers) const;
    int GetChannelCount() const { return m_ChannelCount; }
    /// nullptr: the mix has no such buffer
    static Frame* Find(std::span<Frame> buffers, s8 index) { return index >= 0 && static_cast<std::size_t>(index) < buffers.size() ? &buffers[static_cast<std::size_t>(index)] : nullptr; }
    Frame* GetInput(std::span<Frame> buffers, int channel) const { return Find(buffers, m_Inputs[channel]); }
    Frame* GetOutput(std::span<Frame> buffers, int channel) const { return Find(buffers, m_Outputs[channel]); }

    // The console's mixes are whole numbers, 16 bits at full scale: the samples as those, and back
    using Samples = s32[kFrameSamples];
    void Read(std::span<Frame> buffers, int channel, Samples& out) const;
    void Write(std::span<Frame> buffers, int channel, const Samples& in) const;

private:
    const int m_MostChannels;
    int m_ChannelCount;
    s8 m_Inputs[kMostBuffers], m_Outputs[kMostBuffers];
    bool m_IsEnabled = true;
};

}  // namespace nn::audio::detail
