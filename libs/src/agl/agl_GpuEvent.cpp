#include "agl/agl_GpuEvent.h"

#include "agl/agl_JobWork.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace agl {

namespace {

struct EventCounter {
    u8 reserved00[0x10] = {};
    s32 values = 0;   // +0x10
};
static_assert(NN_OFFSETOF(EventCounter, values) == 0x10);

struct FrameCounter {
    u8 reserved00[0xc] = {};
    u32 frame = 0;   // +0xc
};
static_assert(NN_OFFSETOF(FrameCounter, frame) == 0xc);

u32 GetFrame() { return (static_cast<FrameCounter*>(hr_pFrameCounter))->frame; }

}  // namespace

s32 GpuEventManager::TakeValue() {
    EventCounter& counter = *static_cast<EventCounter*>(hr_pFrameCounter);
    return nn::os::AtomicRef<s32>(counter.values).fetch_add(1, nn::os::MemoryOrder_Relaxed);
}

s32 GpuEventManager::TakeEvent() { return nn::os::AtomicRef<s32>(eventsTaken).fetch_add(1, nn::os::MemoryOrder_Relaxed); }

void GpuEventManager::Wait(DrawHolder& holder, u16 event, u32 value) const {
    constexpr u32 kWaitEqual = 0;
    if ((flags & Flag_NoEvents) != 0) return;
    const Job& job = jobs[holder.jobKind];
    if (job.pQueue == nullptr || (job.flags & Job::Flag_UsesEvents) == 0) return;
    Event& waited = pEvents[event < eventCount ? event : 0u];
    if (JobWork::KeepWait(holder.pCommands, &waited.object, kWaitEqual, value)) return;   // DEVIATION(job-work-kept)
    nn::gfx::CommandBuffer(holder.pCommands).WaitEvent(&waited.object, kWaitEqual, value);
}

void GpuEventManager::Signal(DrawHolder& holder, u16 event, u32 value) const {
    constexpr u32 kSignalAll = 0;
    constexpr u32 kAtBottom = 2;
    constexpr u32 kNoFlush = 0;
    if ((flags & Flag_NoSignals) != 0) return;
    const Job& job = jobs[holder.jobKind];
    if (job.pQueue == nullptr || (job.flags & Job::Flag_SignalsEvents) == 0) return;
    nn::gfx::CommandBuffer(holder.pCommands).SignalEvent(&pEvents[event < eventCount ? event : 0u].object, kSignalAll,
                                                            kAtBottom, kNoFlush, value);
}

void ListEvent::Begin() {
    frame = GetFrame();
    index = NoEvent;
}

bool ListEvent::IsOfThisFrame() const { return frame == GetFrame(); }

void ListEvent::Take() {
    nn::os::LockMutex(&mutex);
    if (index == NoEvent) {
        value = static_cast<u32>(GpuEventManager::TakeValue());
        index = static_cast<s16>(GpuEventManager::Get().TakeEvent());
    }
    nn::os::UnlockMutex(&mutex);
}

void ListEvent::Signal(DrawHolder& holder) {
    Take();
    GpuEventManager::Get().Signal(holder, static_cast<u16>(index), value);
}

void ListEvent::Wait(DrawHolder& holder) {
    Take();
    GpuEventManager::Get().Wait(holder, static_cast<u16>(index), value);
}

}  // namespace agl
