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

namespace agl::driver {

namespace {

// The rooms sead takes from the heap: for NVN's queue (larger than NVN's), a lock, the time stamps (the game's 0xc0)
constexpr u64 kQueueRoom = 0x3000;
constexpr u64 kMutexRoom = sizeof(nn::os::MutexType);
constexpr s32 kPage = 0x1000;
constexpr u32 kSyncEventWordSize = 4;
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
    QueueSlotFlag::NoFragmentInterlock,
    QueueSlotFlag::WithPrimaryQueue,
    QueueSlotFlag::WithPrimaryQueue,
    QueueSlotFlag::FlushFence | QueueSlotFlag::WithPrimaryQueue,
    QueueSlotFlag::QueueFlag4,
    QueueSlotFlag::FlushFence | QueueSlotFlag::QueueFlag4,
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
    queues[0].pQueue = static_cast<NvnQueueObject*>(device.pQueue);
    queues[0].pMutex = &device.queueMutex;
    for (s32 i = 0; i < QueueCount; ++i) {
        QueueSlot& slot = queues[i];
        const QueueSlotFlag old = slot.flags;
        slot.flags = old | QueueSlotFlag::Always;   // (stored once before the kind, as the game)
        const QueueSlotFlag kept = settings.makesQueue[i] != 0
                                       ? (old & ~QueueSlotFlag::Kinds) | QueueSlotFlag::Always | QueueSlotFlag::Made
                                       : (old | QueueSlotFlag::Always) & ~(QueueSlotFlag::Made | QueueSlotFlag::Kinds);
        slot.flags = kept | kQueueKinds[i];
        slot.computeMemorySize = settings.queues[i].computeMemorySize;
        slot.commandMemorySize = settings.queues[i].commandMemorySize;
        slot.controlMemorySize = settings.queues[i].controlMemorySize;
    }

    // the queues of their own
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    auto* const pNvnDevice = static_cast<NvnDeviceObject*>(device.pNvnDevice);
    for (s32 i = 0; i < QueueCount; ++i) {
        QueueSlot& slot = queues[i];
        if (!nn::util::HasAny(slot.flags, QueueSlotFlag::Made)) continue;
        NvnQueueBuilderObject builder = {};
        gfx.QueueBuilderSetDefaults(&builder);
        gfx.QueueBuilderSetDevice(&builder, pNvnDevice);
        nn::gfx::QueueFlags nvnFlags = nn::util::HasAny(slot.flags, QueueSlotFlag::NoFragmentInterlock)
                                           ? nn::gfx::QueueFlags::NoFragmentInterlock
                                           : nn::gfx::QueueFlags::None;
        if (nn::util::HasAny(slot.flags, QueueSlotFlag::WithPrimaryQueue)) {
            nvnFlags |= nn::gfx::QueueFlags::Flag2;
            gfx.QueueBuilderSetPrimaryQueue(&builder, queues[0].pQueue);
        }
        if (nn::util::HasAny(slot.flags, QueueSlotFlag::QueueFlag4)) nvnFlags |= nn::gfx::QueueFlags::Flag4;
        gfx.QueueBuilderSetFlags(&builder, nvnFlags);
        gfx.QueueBuilderSetComputeMemorySize(&builder, slot.computeMemorySize);
        gfx.QueueBuilderSetCommandMemorySize(&builder, slot.commandMemorySize);
        gfx.QueueBuilderSetControlMemorySize(&builder, slot.controlMemorySize);
        slot.queueMemorySize = gfx.QueueBuilderGetQueueMemorySize(&builder);
        slot.pQueueMemory = static_cast<u8*>(detail::AllocHeapMemory(pHeap, static_cast<u64>(slot.queueMemorySize), kPage));
        gfx.QueueBuilderSetQueueMemory(&builder, slot.pQueueMemory, slot.queueMemorySize);
        auto* pQueue = static_cast<NvnQueueObject*>(detail::AllocHeapMemory(pHeap, kQueueRoom, 8));
        gfx.QueueInitialize(pQueue, &builder);
        slot.pQueue = pQueue;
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
    s32 madeCount = syncEventCount;
    if (void* pMemory = pHeap->TryAlloc(sizeof(SyncEvent) * static_cast<u32>(count), 8)) {
        auto* pEvents = static_cast<SyncEvent*>(pMemory);
        for (s32 i = 0; i < count; ++i) pEvents[i].state = kSyncEventMade;
        syncEventCount = count;
        pSyncEvents = pEvents;
        madeCount = count;
    }

    // their words
    GPUMemBlockDesc desc;
    desc.size = static_cast<u64>(static_cast<s64>(madeCount));
    desc.pHeap = pHeap;
    desc.alignment = kSyncEventWordSize;
    desc.kind = nn::util::ToUnderlying(detail::MemoryAttribute::SyncEvents);
    desc.pName = "agl::driver::QueueArray(SyncEvent)";
    AllocGPUMemBlockOfKind(syncEventMemory, desc, kSyncEventWordSize);
    for (s32 i = 0; i < syncEventCount; ++i) {
        NvnEventBuilderObject builder = {};
        gfx.EventBuilderSetDefaults(&builder);
        detail::MemoryPool* pPool = syncEventMemory.GetMemoryPool();
        const u64 base = pPool != nullptr ? syncEventMemory.GetMemoryPoolOffset() : 0;
        const auto* pNvnPool = static_cast<const NvnMemoryPoolObject*>(pPool != nullptr ? pPool->GetNvnMemoryPool() : nullptr);
        gfx.EventBuilderSetStorage(&builder, pNvnPool, static_cast<s64>(base + kSyncEventWordSize * static_cast<u32>(i)));
        gfx.EventInitialize(&pSyncEvents[i].event, &builder);
    }

    for (NvnSyncObject& fence : fences) gfx.NvnSyncInitialize(&fence, pNvnDevice);

    if (pTimestampHeap != nullptr) {
        auto* pSet = static_cast<gsys::GpuTimestampSet*>(detail::AllocHeapMemory(pTimestampHeap, sizeof(gsys::GpuTimestampSet), 8));
        pSet->Construct();
        pTimestamps = pSet;
        pSet->Create(kTimestampReports, pTimestampHeap);
    }
    Reset(true);
}

void DriverQueues::Destruct() {
    pVtable = engine::pDriverQueuesVtable + kVtableHeader;
    nn::gfx::ResourceBackend& gfx = nn::gfx::GetResourceBackend();
    for (QueueSlot& slot : queues) {
        if (slot.pQueue != nullptr && nn::util::HasAny(slot.flags, QueueSlotFlag::Made)) {
            gfx.QueueFinalize(slot.pQueue);
            if (slot.pQueue != nullptr) engine::heap_delete(slot.pQueue, kQueueRoom);
            if (slot.pQueueMemory != nullptr) engine::heap_delete(slot.pQueueMemory, sizeof(u8));
            if (nn::os::MutexType* pMutex = slot.pMutex) {
                nn::os::FinalizeMutex(pMutex);
                engine::heap_delete(pMutex, kMutexRoom);
            }
        }
        for (sead::PtrArray<lyr::LayerList>& lists : slot.waiting) FreeList(lists);
    }
    for (s32 i = 0; i < syncEventCount; ++i) gfx.EventFinalize(&pSyncEvents[i].event);
    for (NvnSyncObject& fence : fences) gfx.NvnSyncFinalize(&fence);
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
