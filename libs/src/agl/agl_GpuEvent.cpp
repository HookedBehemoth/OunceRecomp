#include "agl/agl_GpuEvent.h"

#include <atomic>

#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace agl {

namespace {

struct EventCounter {
    u8 reserved00[0x10] = {};
    s32 values = 0;   // +0x10
};
static_assert(NN_OFFSETOF(EventCounter, values) == 0x10);

}  // namespace

s32 GpuEventManager::TakeValue() {
    EventCounter& counter = **static_cast<EventCounter**>(engine::GetAddresses().pEventCounter);
    return std::atomic_ref<s32>(counter.values).fetch_add(1, std::memory_order_relaxed);
}

s32 GpuEventManager::TakeEvent() { return std::atomic_ref<s32>(eventsTaken).fetch_add(1, std::memory_order_relaxed); }

void GpuEventManager::Wait(DrawHolder& holder, u16 event, u32 value) const {
    constexpr u32 kWaitEqual = 0;
    if ((flags & Flag_NoEvents) != 0) return;
    const Job& job = jobs[holder.jobKind];
    if (job.pQueue == nullptr || (job.flags & Job::Flag_UsesEvents) == 0) return;
    nvn::GetProcs().CommandBufferWaitEvent(holder.pCommands, &pEvents[event < eventCount ? event : 0u], kWaitEqual, value);
}

void GpuEventManager::Signal(DrawHolder& holder, u16 event, u32 value) const {
    constexpr u32 kSignalWrite = 0;
    constexpr u32 kAfterAll = 2;
    if ((flags & Flag_NoSignals) != 0) return;
    const Job& job = jobs[holder.jobKind];
    if (job.pQueue == nullptr || (job.flags & Job::Flag_Signals) == 0) return;
    nvn::GetProcs().CommandBufferSignalEvent(holder.pCommands, &pEvents[event < eventCount ? event : 0u], kSignalWrite, kAfterAll, 0, value);
}

}  // namespace agl
