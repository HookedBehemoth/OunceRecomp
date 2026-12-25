#include "agl/agl_DriverQueues.h"

#include <new>

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_LayerList.h"
#include "gsys/gsys_DynamicResolution.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "sead/sead_Heap.h"

namespace agl {
__attribute__((weak)) extern const unsigned char s_ListMemoryVirtuals[];
}  // namespace agl

namespace agl::driver {

namespace {

constexpr u64 kMutexRoom = sizeof(nn::os::MutexType);
constexpr s32 kMinSyncEvents = DriverQueues::QueueCount;
constexpr u8 kSyncEventMade = 6;
constexpr s32 kTimestampReports = 6;
constexpr usize kVtableHeader = 0x10;   // (a vtable symbol's address to its first function)

/// sead's PtrArray::freeBuffer (f_834891e0): the room given back to the heap that holds it, the array empty
void FreeList(sead::PtrArray<lyr::LayerList>& list) {
    if (list.mPtrs == nullptr) return;
    sead::FreeOnHeap(list.mPtrs, nullptr);
    list.mPtrs = nullptr;
    list.mPtrNum = 0;
    list.mPtrNumMax = 0;
}

// Each queue's own kind bits
constexpr QueueSlotFlag kQueueKinds[DriverQueues::QueueCount] = {
    QueueSlotFlag::Primary,
    QueueSlotFlag::WithPrimaryQueue,
    QueueSlotFlag::WithPrimaryQueue,
    QueueSlotFlag::ForCpu | QueueSlotFlag::WithPrimaryQueue,
    QueueSlotFlag::HeadSetsPools,
    QueueSlotFlag::ForCpu | QueueSlotFlag::HeadSetsPools,
};

}  // namespace

void DriverQueues::Initialize(const QueueMemorySettings& settings, sead::Heap* pHeap, sead::Heap* pTimestampHeap) {
    pHeap->GetFreeSize();   // (the game asks; the answer is not used)
    s32 madeQueues = 0;
    for (s32 i = 0; i < QueueCount; ++i) madeQueues += settings.makesQueue[i];
    if (nn::util::HasAny(settings.overlapChoice, OverlapChoice::Off)) {
        overlapMode = 0;
    } else if (nn::util::HasAny(settings.overlapChoice, OverlapChoice::On)) {
        overlapMode = 1;
    }

    s32 listCount = 0;
    if (madeQueues != 0) {
        auto* pBuffer = static_cast<lyr::ListRecorder*>(detail::AllocHeapMemory(pHeap, sizeof(lyr::ListRecorder), 8));
        pBuffer->Construct();
        pRecorder = pBuffer;
        pBuffer->Initialize(settings.dlBuffer, pHeap, pTimestampHeap);
        listCount = settings.dlBuffer.listCount;
    }

    // the first queue is the device's
    GraphicsDevice& device = GetGraphicsDevice();
    queues[0].pQueue = device.pQueue;
    queues[0].pMutex = &device.queueMutex;
    for (s32 i = 0; i < QueueCount; ++i) {
        QueueSlot& slot = queues[i];
        const QueueSlotFlag old = slot.flags;
        slot.flags = old | QueueSlotFlag::Always;   // (stored once before the kind, as the game)
        const QueueSlotFlag kept = settings.makesQueue[i] != 0
                                       ? (old & ~QueueSlotFlag::Kinds) | QueueSlotFlag::Always | QueueSlotFlag::Made
                                       : (old | QueueSlotFlag::Always) & ~(QueueSlotFlag::Made | QueueSlotFlag::Kinds);
        slot.flags = kept | kQueueKinds[i];
    }

    // the queues of their own
    for (QueueSlot& slot : queues) {
        if (!nn::util::HasAny(slot.flags, QueueSlotFlag::Made)) continue;
        slot.pQueue = new (detail::AllocHeapMemory(pHeap, sizeof(nn::gfx::Queue), alignof(nn::gfx::Queue))) nn::gfx::Queue();
        auto* pMutex = static_cast<nn::os::MutexType*>(detail::AllocHeapMemory(pHeap, kMutexRoom, 8));
        nn::os::InitializeMutex(pMutex, true, 0);
        slot.pMutex = pMutex;
    }

    // each queue's two lists' arrays; two sync events a list a queue
    s32 syncEvents = 0;
    if (listCount >= 1) {
        for (s32 i = 0; i < QueueCount; ++i) {
            QueueSlot& slot = queues[i];
            if (slot.pQueue == nullptr) continue;
            for (sead::PtrArray<lyr::LayerList>& lists : slot.waiting) lists.allocBuffer(listCount, pHeap, 8);
            syncEvents += 2 * listCount;
        }
    }
    const s32 count = syncEvents > kMinSyncEvents ? syncEvents : kMinSyncEvents;
    if (void* pMemory = pHeap->TryAlloc(sizeof(SyncEvent) * static_cast<u32>(count), 8)) {
        auto* pEvents = static_cast<SyncEvent*>(pMemory);
        for (s32 i = 0; i < count; ++i) (new (&pEvents[i]) SyncEvent())->state = kSyncEventMade;
        syncEventCount = count;
        pSyncEvents = pEvents;
    }
    for (nn::gfx::Sync& fence : fences) fence = nn::gfx::Sync();

    if (pTimestampHeap != nullptr) {
        auto* pSet = static_cast<gsys::GpuTimestampSet*>(detail::AllocHeapMemory(pTimestampHeap, sizeof(gsys::GpuTimestampSet), 8));
        pSet->Construct();
        pTimestamps = pSet;
        pSet->Create(kTimestampReports, pTimestampHeap);
    }
    Reset(true);
}

void DriverQueues::Construct() {
    pVtable = engine::pDriverQueuesVtable + kVtableHeader;
    for (QueueSlot& slot : queues) {
        slot.pQueue = nullptr;
        slot.pMutex = nullptr;
        for (sead::PtrArray<lyr::LayerList>& lists : slot.waiting) lists.setBuffer(0, nullptr);
        for (u8& byte : slot.reserved30) byte = 0;
        slot.flags = QueueSlotFlag::None;
        slot.listCount = 0;
    }
    flags = DriverFlag::Made;
    submitFlags = SubmitFlag::None;
    pRecorder = nullptr;
    pFramework = nullptr;
    pTimestamps = nullptr;
    lastTimestamp = 0;
    pCurrentReport = nullptr;
    pLastReport = nullptr;
    recordBank = 0;
    submitBank = 0;
    nn::os::InitializeMutex(&submitMutex, true, 0);
    nextSyncEvent = 0;
    syncEventCount = 0;
    pSyncEvents = nullptr;
    syncEventMemory.Construct(s_ListMemoryVirtuals, nullptr);
    overlapMode = 0;
}

// driver_queues_reset
void DriverQueues::Reset(bool resetDLBuffer) {
    recordBank = static_cast<u8>(~recordBank & 1u);
    for (QueueSlot& slot : queues) {
        slot.waiting[recordBank].clear();
        slot.listCount = 0;
    }
    if (pRecorder != nullptr) pRecorder->Reset(resetDLBuffer);
    nextSyncEvent = 0;
}

void DriverQueues::Destruct() {
    pVtable = engine::pDriverQueuesVtable + kVtableHeader;
    for (QueueSlot& slot : queues) {
        if (slot.pQueue != nullptr && nn::util::HasAny(slot.flags, QueueSlotFlag::Made)) {
            engine::heap_delete(slot.pQueue, sizeof(nn::gfx::Queue));
            if (nn::os::MutexType* pMutex = slot.pMutex) {
                nn::os::FinalizeMutex(pMutex);
                engine::heap_delete(pMutex, kMutexRoom);
            }
        }
        for (sead::PtrArray<lyr::LayerList>& lists : slot.waiting) FreeList(lists);
    }
    if (pSyncEvents != nullptr) {
        sead::FreeOnHeap(pSyncEvents, nullptr);
        pSyncEvents = nullptr;
        syncEventCount = 0;
    }
    if (pRecorder != nullptr) pRecorder->Delete();
    if (pTimestamps != nullptr) pTimestamps->Delete();
    // (the game stores the block's own class's table first; Destruct stores the base's)
    syncEventMemory.Destruct();
    nn::os::FinalizeMutex(&submitMutex);
}

}  // namespace agl::driver
