#pragma once

#include "host/host_Mutex.h"
#include "nn/gs/gs_NativeSync.h"
#include "nn/os/os_Event.h"

namespace nn::gs {

/// The fences of the picture buffers that the video decoders hand out before their pictures, each reached on its own. The
/// game's movie library waits for one as a sync point event (nn::syncpt), or tries it as a native sync
class VideoFences {
public:
    NativeSyncHandle Give();
    /// The events that wait for it are signalled
    void Reach(NativeSyncHandle fence);
    /// True of a handle that is no fence, and of one that was reached
    bool IsReached(NativeSyncHandle sync);

    /// Signals the event once the fence is reached. False: it is, and the event is not signalled
    bool SignalWhenReached(os::SystemEventType* pEvent, NativeSyncHandle sync);
    /// The event is not signalled any more
    void Cancel(const os::SystemEventType* pEvent);
    bool IsWaiting(const os::SystemEventType* pEvent);

private:
    static constexpr int kMostOpen = 256;   ///< (16 buffers a decoder)
    static constexpr int kMostWaiters = 32;
    struct Waiter {
        os::SystemEventType* pEvent;
        u64 fence;
    };
    bool IsOpen(u64 fence) const;
    Waiter* Find(const os::SystemEventType* pEvent);
    void Remove(Waiter* pWaiter) { *pWaiter = m_Waiters[--m_WaiterCount]; }

    host::Mutex m_Mutex;
    u64 m_Given = 0;
    u64 m_Open[kMostOpen]{};   ///< given and not reached
    int m_OpenCount = 0;
    Waiter m_Waiters[kMostWaiters]{};
    int m_WaiterCount = 0;
};
VideoFences& GetVideoFences();

}  // namespace nn::gs
