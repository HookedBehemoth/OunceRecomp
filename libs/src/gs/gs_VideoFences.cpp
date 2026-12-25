#include "nn/gs/gs_VideoFences.h"

#include <algorithm>

namespace nn::gs {

namespace {

constexpr u64 kFenceTag = 0x5EC0000000000000, kFenceMask = 0x0000FFFFFFFFFFFF;

bool IsFence(NativeSyncHandle sync) { return (sync.value & ~kFenceMask) == kFenceTag; }

constinit VideoFences s_Fences;

}  // namespace

VideoFences& GetVideoFences() { return s_Fences; }

VideoFences::Waiter* VideoFences::Find(const os::SystemEventType* pEvent) {
    Waiter* pEnd = m_Waiters + m_WaiterCount;
    Waiter* pWaiter = std::ranges::find(m_Waiters, pEnd, pEvent, &Waiter::pEvent);
    return pWaiter != pEnd ? pWaiter : nullptr;
}

NativeSyncHandle VideoFences::Give() {
    const host::ScopedLock lock(m_Mutex);
    return {kFenceTag | (++m_Given & kFenceMask)};
}

void VideoFences::Reach(NativeSyncHandle fence) {
    os::SystemEventType* pDue[kMostWaiters];
    int count = 0;
    {
        const host::ScopedLock lock(m_Mutex);
        m_Reached = std::max(m_Reached, fence.value & kFenceMask);
        for (int i = 0; i < m_WaiterCount;) {
            if (m_Waiters[i].fence > m_Reached) {
                ++i;
                continue;
            }
            pDue[count++] = m_Waiters[i].pEvent;
            Remove(&m_Waiters[i]);
        }
    }
    for (int i = 0; i < count; ++i) os::SignalSystemEvent(pDue[i]);
}

bool VideoFences::IsReached(NativeSyncHandle sync) {
    if (!IsFence(sync)) return true;
    const host::ScopedLock lock(m_Mutex);
    return (sync.value & kFenceMask) <= m_Reached;
}

bool VideoFences::SignalWhenReached(os::SystemEventType* pEvent, NativeSyncHandle sync) {
    if (!IsFence(sync)) return false;
    const host::ScopedLock lock(m_Mutex);
    const u64 fence = sync.value & kFenceMask;
    if (fence <= m_Reached) return false;
    if (Waiter* pWaiter = Find(pEvent)) {
        pWaiter->fence = fence;
        return true;
    }
    if (m_WaiterCount == kMostWaiters) return false;
    m_Waiters[m_WaiterCount++] = {pEvent, fence};
    return true;
}

void VideoFences::Cancel(const os::SystemEventType* pEvent) {
    const host::ScopedLock lock(m_Mutex);
    if (Waiter* pWaiter = Find(pEvent)) Remove(pWaiter);
}

bool VideoFences::IsWaiting(const os::SystemEventType* pEvent) {
    const host::ScopedLock lock(m_Mutex);
    return Find(pEvent) != nullptr;
}

}  // namespace nn::gs
