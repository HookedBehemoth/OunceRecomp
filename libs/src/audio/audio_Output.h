#pragma once

#include <atomic>
#include <cstdio>
#include <span>

#include "audio_Frame.h"
#include "host/host_Mutex.h"

namespace nn::audio::detail {

/// What the game's sound is played on: the system's default device, 10 ms blocks ahead of it, and audio.dump's file. The renderer
/// fills the blocks in turn; the device's thread takes the full ones in order, and silence when there is none.
///
/// A device that takes nothing for 1.5 s (a headset that was pulled out) is left and the default one opened again. 10 s after the
/// opening the log says how much it took and how loud the game was, which tells a silent game from a deaf device
class Output {
public:
    static constexpr int kMostSpeakers = 6;

    constexpr Output() = default;
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;

    /// The speakers that the game mixes for: 2, or 6 for 5.1, by audio_output or the default device. The same for the whole run,
    /// as the game asks once
    int GetSpeakerCount();

    // The renderer's
    void Open();
    /// The channels that Play takes; the speakers' count, or 2 for a device that has no 5.1
    int GetChannelCount() const { return m_ChannelCount; }
    /// A frame of 16-bit samples, the channels in turn; dropped when the device is behind
    void Play(std::span<const s16> frame);
    /// A device is being opened: that may take a second, which the renderer does not wait for
    bool IsOpening() const { return m_Opening.load(std::memory_order_acquire) == Opening::Runs; }
    /// The file's lengths, which are written each second too: the process may end without notice
    void FinishDump();

private:
    static constexpr int kBlocks = 10;
    static constexpr int kBlockFrames = 2;
    static constexpr int kMostReopenings = 6;

    /// One that was opened. SDL's stay for the process's life: an older one plays silence
    struct Device {
        Output* pOutput;
    };

    enum class Opening : int { None, Runs, Ended };

    /// Null: it did not open
    Device* OpenDevice(int channelCount);
    /// Into m_pOpened and m_OpenedChannelCount; but for the first on a thread of its own, OpenAside
    void OpenDevices();
    void OpenAside();
    void StartOpening();
    /// What was opened is played on from now on, or another try is made later
    void TakeOpened();
    void SetDevice(const Device* pDevice, int channelCount);
    void Reopen();
    void Pull(const Device* pDevice, std::span<u8> out);
    void WriteDump(std::span<const s16> frame);
    size_t GetBlockSize() const { return static_cast<size_t>(kBlockFrames * kFrameSamples * m_ChannelCount); }   ///< in samples

    host::Once m_AsksSpeakers;
    int m_SpeakerCount = 2;
    int m_ChannelCount = 2;

    s16 m_Blocks[kBlocks][kBlockFrames * kFrameSamples * kMostSpeakers] = {};
    std::atomic<bool> m_IsFull[kBlocks] = {};   ///< the device's until it has taken the last byte
    int m_FillBlock = 0, m_FillFrames = 0;

    host::Mutex m_PlayMutex;   ///< the next three
    const Device* m_pDevice = nullptr;
    int m_PlayBlock = 0;
    size_t m_PlayedBytes = 0;   ///< of that block

    std::atomic<Opening> m_Opening{Opening::None};
    Device* m_pOpened = nullptr;   ///< (these two are that thread's while it runs)
    int m_OpenedChannelCount = 0;

    s64 m_OpenedNs = 0, m_StalledNs = 0;   ///< (0: it takes the blocks)
    int m_Reopenings = 0, m_Errors = 0;
    s64 m_RetryNs = 0, m_RetryWaitNs = 0;   ///< (0: it was opened, or there is to be none) the next try, after twice as long each time up to a minute
    int m_FilledCount = 0, m_Peak = 0;
    bool m_IsReported = false;

    std::FILE* m_pDump = nullptr;
    u32 m_DumpBytes = 0;
    int m_DumpFrames = 0;
};
/// The game's
Output& GetOutput();

}  // namespace nn::audio::detail
