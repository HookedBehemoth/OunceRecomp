#pragma once

#include <atomic>

#include "audio_Mixer.h"
#include "host/host_Mutex.h"
#include "nn/os/os_Event.h"

namespace nn::audio::detail {

/// The time after `deadlineNs` that the renderer sleeps to, a frame later on the same grid: one that woke late renders the frames it
/// owes at once, or the sound would stay behind the picture for good. After more than 3 s (the PC slept) it begins anew from now
s64 GetNextDeadline(s64 nowNs, s64 deadlineNs, s64 periodNs);

/// The thread that renders the game's sound, a frame every 5 ms, and tells the game of each
class Renderer {
public:
    constexpr Renderer() = default;

    void Open(os::SystemEventType* pEvent);
    void SetRunning(bool isRunning);
    void Close();
    s64 GetFrameCount() const { return m_FrameCount.load(std::memory_order_relaxed); }

private:
    void ThreadMain();

    host::Mutex m_Mutex;   ///< the event and whether it runs: held while the event is set, so that a closed renderer sets it no more
    os::SystemEventType* m_pEvent = nullptr;
    bool m_IsRunning = false;
    bool m_HasThread = false;
    std::atomic<s64> m_FrameCount{0};
};

}  // namespace nn::audio::detail
