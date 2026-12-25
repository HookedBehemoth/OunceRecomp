#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_PtrArray.h"

// agl::driver's queues (the render manager's +0x28): the device's queue and the queues of its own, each with its lock and
// two waiting lists' arrays, the frame's sync events and fences, the DL buffer and the GPU time stamps; what the CPU
// submits to them

namespace sead {
struct Framework;
class Heap;
}

namespace gsys {
struct GpuTimestampReport;
struct GpuTimestampSet;
}

namespace agl {

struct DrawHolder;
struct QueueMemorySettings;

namespace lyr {
struct LayerList;
struct ListRecorder;
}  // namespace lyr

namespace driver {

/// A queue's flags (QueueSlot::flags): the kind bits the queue is made with, and what its lists do by them
enum class QueueSlotFlag : u16 {
    None = 0,
    Made = 1u << 0,                 // an NVN queue of its own (the settings' makesQueue)
    FlushFence = 1u << 1,           // its fences flush for the CPU; its head list waits for no event (the fourth and the
                                    // sixth queue's)
    WithPrimaryQueue = 1u << 2,     // made with the device's queue as its primary (and NVN's queue flag 4); its head list
                                    // sets the pools, the scratch memory and the compute priority (DriverFlag::HeadInitPools)
    QueueFlag4 = 1u << 3,           // NVN's queue flag 0x10; its head list sets the pools (DriverFlag::HeadInitScratch)
    NoFragmentInterlock = 1u << 4,  // NVN's queue flag 1 (the device's queue's); its head list reports a time stamp and
                                    // waits for no event
    Submits = 1u << 10,             // what its lists record is submitted
    Fences = 1u << 11,              // a list submitted at once is fenced
    ComputeHighPriority = 1u << 13,
    Always = 0x1d80,                // (Submits, Fences and bits 7, 8 and 12: always set)
    Kinds = FlushFence | WithPrimaryQueue | QueueFlag4 | NoFragmentInterlock,   // (the queue's own)
    NoHeadWait = FlushFence | NoFragmentInterlock,
};
NN_UTIL_ENUM_FLAGS(QueueSlotFlag)

/// The queues' flags (DriverQueues::flags)
enum class DriverFlag : u16 {
    None = 0,
    AsyncCompute = 1u << 0,      // a compute list of its own, else the work goes into the parent's list
    RestoreOverlap = 1u << 2,
    AlwaysSetOverlap = 1u << 3,
    HeadSignalEvent = 1u << 4,
    HeadWaitEvent = 1u << 5,
    HeadInitPools = 1u << 6,
    HeadInitScratch = 1u << 7,
    HeadAny = HeadWaitEvent | HeadInitPools | HeadInitScratch,
};
NN_UTIL_ENUM_FLAGS(DriverFlag)

/// How the lists are submitted (DriverQueues::submitFlags)
enum class SubmitFlag : u16 {
    None = 0,
    OverlapOff = 1u << 5,   // (wins over OverlapOn)
    OverlapOn = 1u << 6,
    NoFence = 1u << 9,      // a list submitted at once is not fenced
    WaitFence = 1u << 13,   // the CPU waits for the fence at once
};
NN_UTIL_ENUM_FLAGS(SubmitFlag)

/// One queue: its NVN queue, its lock, its two lists' arrays, its sizes
struct QueueSlot {
    static constexpr u32 BankCount = 2;

    NvnQueueObject* pQueue = nullptr;                  // +0x00: the device's for the first
    nn::os::MutexType* pMutex = nullptr;               // +0x08: the device's queue lock for the first
    sead::PtrArray<lyr::LayerList> waiting[BankCount] = {};   // +0x10: the lists that wait for the frame's submit, by turns
    u8* pQueueMemory = nullptr;                        // +0x30
    s64 computeMemorySize = 0;                         // +0x38
    s64 commandMemorySize = 0;                         // +0x40
    s64 controlMemorySize = 0;                         // +0x48
    s64 queueMemorySize = 0;                           // +0x50
    QueueSlotFlag flags = QueueSlotFlag::None;         // +0x58
    u8 reserved5a[2] = {};
    s32 listCount = 0;                                 // +0x5c: the compute lists begun

    bool CanSubmit() const { return pQueue != nullptr && nn::util::HasAny(flags, QueueSlotFlag::Submits); }
    /// The handles submitted under the queue's lock, then the queue flushed or finished
    void Submit(s32 count, nn::gfx::NativeCommandList* const* ppLists, bool flushes, bool finishes) const;
    void Submit(const nn::gfx::CommandListRef& list, bool flushes, bool finishes) const;
};
static_assert(NN_OFFSETOF(QueueSlot, pQueueMemory) == 0x30);
static_assert(NN_OFFSETOF(QueueSlot, flags) == 0x58);
static_assert(NN_OFFSETOF(QueueSlot, listCount) == 0x5c);
static_assert(sizeof(QueueSlot) == 0x60);

/// A frame's sync event (agl::driver::QueueArray(SyncEvent)'s)
struct SyncEvent {
    NvnEventObject event;   // +0x00
    u8 state = 0;           // +0x40: 6 when made
    u8 reserved41[7] = {};
};
static_assert(sizeof(SyncEvent) == 0x48);

/// The render manager's queues (RenderManager::driverQueues): what the CPU submits, the lists that wait for the frame's
/// submit, the fences, the time stamps of the head lists
struct DriverQueues {
    static constexpr s32 QueueCount = 6;

    const void* pVtable = nullptr;                 // +0x000: the image's (driver_queues_destruct in slot 0)
    QueueSlot queues[QueueCount];                  // +0x008
    DriverFlag flags = DriverFlag::None;           // +0x248
    SubmitFlag submitFlags = SubmitFlag::None;     // +0x24a
    u8 reserved24c[4] = {};
    lyr::ListRecorder* pRecorder = nullptr;        // +0x250: the DL buffer (agl::lyr::RenderDLBuffer), when a queue is made
    sead::Framework* pFramework = nullptr;         // +0x258: the game's (gsys::SystemTask::Prepare)
    gsys::GpuTimestampSet* pTimestamps = nullptr;  // +0x260: six reports each, when there is a time stamp heap
    u64 lastTimestamp = 0;                         // +0x268: the head list's last, in nanoseconds
    gsys::GpuTimestampReport* pCurrentReport = nullptr;   // +0x270
    gsys::GpuTimestampReport* pLastReport = nullptr;      // +0x278
    u8 recordBank = 0;                             // +0x280: of the waiting lists
    u8 submitBank = 0;                             // +0x281
    u8 reserved282[6] = {};
    nn::os::MutexType submitMutex;                 // +0x288
    u8 reserved2a8[8] = {};
    s32 syncEventCount = 0;                        // +0x2b0
    u8 reserved2b4[4] = {};
    SyncEvent* pSyncEvents = nullptr;              // +0x2b8
    NvnSyncObject fences[QueueCount];              // +0x2c0
    GPUMemBlockBase syncEventMemory;               // +0x440: the sync events' words (4 bytes each)
    u8 overlapMode = 0;                            // +0x480: the usual one (the settings' overlapChoice)

    /// The queues of the settings (those made: their NVN queue, its memory and lock, from the heap), the DL buffer when
    /// any is made, each queue's two lists' arrays, the sync events (two a list a queue, at least six) with their words,
    /// the six fences, the GPU time stamps on the time stamp heap; then the frame reset (gfx_device_queues_events_init)
    GUEST_REPLACE(gfx_device_queues_events_init) void Initialize(const QueueMemorySettings& settings, sead::Heap* pHeap,
                                                                 sead::Heap* pTimestampHeap);
    /// The frame's lists by turns, the counts cleared (driver_queues_reset)
    GUEST_CALL(driver_queues_reset) void Reset(bool resetDLBuffer);
    /// The destructor's body (driver_queues_destruct): its table; each queue made finalized and given back with its
    /// memory and lock; each queue's two lists' arrays freed; the sync events and the fences finalized, the events freed;
    /// the DL buffer and the time stamps deleted; the events' memory block ended and the submit lock finalized
    GUEST_REPLACE(driver_queues_destruct) void Destruct();

    /// Begins a compute list of the queue
    s32 BeginList(DrawHolder& holder, u32 queue, s32 sortKey, bool isHead);
    /// The game's: BeginList(holder, queue, sortKey, true)
    GUEST_REPLACE(jobs_begin_list) s32 BeginList(DrawHolder& holder, u32 queue, s32 sortKey);
    /// Begins the frame's head lists across all queues
    GUEST_REPLACE(frame_head_begin) void BeginHead(DrawHolder* pHolder);
    /// Ends the holder's list: it waits for the frame's submit, or is submitted now and fenced
    GUEST_REPLACE(job_gpu_sync) void EndList(DrawHolder& holder, u32 queue, s32 listIndex, bool submitsNow);
    /// Submits what the holder has recorded so far and records on
    GUEST_REPLACE(holder_submit) void Submit(DrawHolder& holder, bool flushes, bool finishes);
    /// All queues' waiting lists, by their sort keys
    GUEST_REPLACE(frame_submit_queues) void SubmitWaiting();
    /// Flushes waiting lists, then submits one handle to the queue (the device's queues: GetDriverQueues())
    GUEST_REPLACE(submit_waiting_and_handle) static void SubmitWaitingAndFrame(NvnQueueObject* pQueue, const nn::gfx::CommandListRef* pFrame);
    /// The lists that have commands (the device's queues: GetDriverQueues())
    GUEST_REPLACE(layer_lists_submit) static void SubmitLists(u32 queue, const lyr::LayerList* const* ppLists, s32 count,
                                                              bool flushes, bool finishes);

private:
    void SubmitNow(const DrawHolder& holder, const lyr::LayerList& list, u32 queue);
};
static_assert(NN_OFFSETOF(DriverQueues, queues) == 0x8);
static_assert(NN_OFFSETOF(DriverQueues, flags) == 0x248);
static_assert(NN_OFFSETOF(DriverQueues, pRecorder) == 0x250);
static_assert(NN_OFFSETOF(DriverQueues, pTimestamps) == 0x260);
static_assert(NN_OFFSETOF(DriverQueues, recordBank) == 0x280);
static_assert(NN_OFFSETOF(DriverQueues, submitMutex) == 0x288);
static_assert(NN_OFFSETOF(DriverQueues, syncEventCount) == 0x2b0);
static_assert(NN_OFFSETOF(DriverQueues, fences) == 0x2c0);
static_assert(NN_OFFSETOF(DriverQueues, syncEventMemory) == 0x440);
static_assert(NN_OFFSETOF(DriverQueues, overlapMode) == 0x480);
static_assert(sizeof(DriverQueues) == 0x488);

}  // namespace driver
}  // namespace agl
