#include "nn/gs/gs_VideoFences.h"

#include <algorithm>

#include "host/host_Log.h"

namespace nn::gs {

namespace {

constexpr u64 kFenceTag = 0x5EC0000000000000, kFenceMask = 0x0000FFFFFFFFFFFF;

bool IsFence(NativeSyncHandle sync) { return (sync.value & ~kFenceMask) == kFenceTag; }

constinit VideoFences s_Fences;

}  // namespace

VideoFences& GetVideoFences() { return s_Fences; }

bool VideoFences::IsOpen(u64 fence) const { return std::find(m_Open, m_Open + m_OpenCount, fence) != m_Open + m_OpenCount; }

VideoFences::Waiter* VideoFences::Find(const os::SystemEventType* pEvent) {
    Waiter* pEnd = m_Waiters + m_WaiterCount;
    Waiter* pWaiter = std::ranges::find(m_Waiters, pEnd, pEvent, &Waiter::pEvent);
    return pWaiter != pEnd ? pWaiter : nullptr;
}

NativeSyncHandle VideoFences::Give() {
    const host::ScopedLock lock(m_Mutex);
    if (m_OpenCount == kMostOpen) host::Fatal("video: %d fences are waited for", m_OpenCount);
    m_Open[m_OpenCount++] = ++m_Given & kFenceMask;
    return {kFenceTag | (m_Given & kFenceMask), 0};
}

void VideoFences::Reach(NativeSyncHandle sync) {
    const host::ScopedLock lock(m_Mutex);   // (also for the signals: after Cancel the event may be gone)
    const u64 fence = sync.value & kFenceMask;
    m_OpenCount = static_cast<int>(std::remove(m_Open, m_Open + m_OpenCount, fence) - m_Open);
    for (int i = 0; i < m_WaiterCount;) {
        if (m_Waiters[i].fence != fence) {
            ++i;
            continue;
        }
        os::SignalSystemEvent(m_Waiters[i].pEvent);
        Remove(&m_Waiters[i]);
    }
}

bool VideoFences::IsReached(NativeSyncHandle sync) {
    if (!IsFence(sync)) return true;
    const host::ScopedLock lock(m_Mutex);
    return !IsOpen(sync.value & kFenceMask);
}

bool VideoFences::SignalWhenReached(os::SystemEventType* pEvent, NativeSyncHandle sync) {
    if (!IsFence(sync)) return false;
    const host::ScopedLock lock(m_Mutex);
    const u64 fence = sync.value & kFenceMask;
    if (!IsOpen(fence)) return false;
    if (Waiter* pWaiter = Find(pEvent)) {
        pWaiter->fence = fence;
        return true;
    }
    if (m_WaiterCount == kMostWaiters) host::Fatal("video: more than %d events wait for fences", kMostWaiters);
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
