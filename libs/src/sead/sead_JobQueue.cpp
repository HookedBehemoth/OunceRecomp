#include "sead/sead_JobQueue.h"

#include "agl/agl_GPUMemBlock.h"
#include "nn/os/os_Atomic.h"
#include "sead/sead_Heap.h"

namespace engine::res {
__attribute__((weak)) extern const char s_EmptyPath[];
}

namespace sead {

__attribute__((weak)) extern const unsigned char s_EventVirtuals[];
__attribute__((weak)) extern const unsigned char s_JobQueueVirtuals[];

namespace {

constexpr s32 kAlignment = 8;

void LockSpin(u32& lock) {
    nn::os::AtomicRef<u32> value(lock);
    for (u32 free = 0; !value.compare_exchange_weak(free, 1u, nn::os::MemoryOrder_Acquire, nn::os::MemoryOrder_Relaxed); free = 0) {
        while (value.load(nn::os::MemoryOrder_Relaxed) == 1) {
        }
    }
}

void UnlockSpin(u32& lock) { nn::os::AtomicRef<u32>(lock).store(0u, nn::os::MemoryOrder_Release); }

}  // namespace

// f_8069f910
void Event::Construct(bool clearsByHand) {
    ConstructDisposer(reinterpret_cast<IDisposer*>(disposer), nullptr, DisposerNullHeap::HoldingHeap);
    *reinterpret_cast<const void**>(disposer) = s_EventVirtuals;
    nn::os::InitializeLightEvent(&event, false, clearsByHand ? nn::os::EventClearMode_ManualClear : nn::os::EventClearMode_AutoClear);
}

// f_810285a0
void JobQueue::Construct() {
    pName = engine::res::s_EmptyPath;
    syncType = 0;
    lock = 0;
    coreMask = 0;
    finished.Construct(true);
    SetGranularity(8);
    for (u32& enabled : coreEnabled) enabled = 0;
    finishedCount = 0;
    pDescription = "NoName";
    capacity = 0;
    ppJobs = nullptr;
    pushedCount = 0;
    takenCount = 0;
    pVirtuals = s_JobQueueVirtuals;
    status = Status::None;
}

// f_80c53450
void JobQueue::Initialize(s32 newCapacity, Heap* pHeap) {
    LockSpin(lock);
    if (newCapacity >= 1) {
        const u64 size = sizeof(Job*) * static_cast<u64>(newCapacity);
        if (auto** const ppNew = static_cast<Job**>(agl::detail::AllocHeapMemory(pHeap, size, kAlignment))) {
            capacity = newCapacity;
            ppJobs = ppNew;
        }
    }
    pushedCount = 0;
    takenCount = 0;
    status = Status::SetUp;
    UnlockSpin(lock);
}

void JobQueue::Clear() {
    status = Status::Cleared;
    pushedCount = 0;
    takenCount = 0;
    syncType = 0;
}

void JobQueue::SetGranularity(u32 count) {
    for (u32& granule : granularity) granule = count;
}

}  // namespace sead
