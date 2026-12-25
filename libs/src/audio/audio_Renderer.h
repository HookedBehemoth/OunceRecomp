#pragma once

#include <atomic>

#include "audio_Mixer.h"
#include "host/host_Mutex.h"
#include "nn/os/os_Event.h"

namespace nn::audio::detail {

/// When the renderer's frames are due: a period apart, on one grid. One that woke late owes frames, and renders them faster than that, or
/// the sound would stay behind the picture for good; but only as fast as the game follows. The aux's ring holds a few frames: without
/// the game in between, the same ones would be played again and again
class FrameSchedule {
public:
    FrameSchedule(s64 nowNs, s64 periodNs) : m_PeriodNs(periodNs), m_DueNs(nowNs + periodNs), m_LastNs(nowNs) {}

    bool IsOwed(s64 nowNs) const { return nowNs >= m_DueNs; }
    /// How long until the next one, with the frames since the game's last update; 0 or less: now
    s64 GetWait(s64 nowNs, int framesSinceUpdate) const;
    /// A frame begins. After more than 3 s (the PC slept) the grid begins anew from now
    void Begin(s64 nowNs);

private:
    s64 m_PeriodNs, m_DueNs, m_LastNs;
};

/// The thread that renders the game's sound, a frame every 5 ms, and tells the game of each
class Renderer {
public:
    constexpr Renderer() = default;

    void Open(os::SystemEventType* pEvent);
    void SetRunning(bool isRunning);
    void Close();
    bool IsRunning() {
        const host::ScopedLock lock(m_Mutex);
        return m_IsRunning;
    }
    s64 GetFrameCount() const { return m_FrameCount.load(std::memory_order_relaxed); }

private:
    void ThreadMain();
    /// Until the next frame begins
    void Sleep(FrameSchedule* pSchedule);

    host::Mutex m_Mutex;   ///< the event and whether it runs: held while the event is set, so that a closed renderer sets it no more
    os::SystemEventType* m_pEvent = nullptr;
    bool m_IsRunning = false;
    bool m_HasThread = false;
    std::atomic<s64> m_FrameCount{0};
};

}  // namespace nn::audio::detail
