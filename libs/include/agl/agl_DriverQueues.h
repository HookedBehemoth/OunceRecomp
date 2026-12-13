#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_PtrArray.h"

// agl::driver's queues (agl::driver::GraphicsDriverMgr's +0x28): the device's queue and the queues of its own, each with
// its lock and two lists' arrays, the frame's sync events and fences, the DL buffer and the GPU time stamps

namespace sead {
class Heap;
}

namespace gsys {
struct GpuTimestampSet;
}

namespace agl {

struct QueueMemorySettings;
struct RenderDLBufferArg;

namespace lyr {

/// agl::lyr::RenderDLBuffer: the jobs' command memory (0x158 bytes, the game's)
struct RenderDLBuffer {
    u8 reserved000[0x158];

    /// Made in its memory (render_dl_buffer_construct)
    GUEST_CALL(render_dl_buffer_construct) void Construct();
    /// Its lists' command and control memory, from the heap (agl_render_dl_buffer)
    GUEST_CALL(agl_render_dl_buffer) void Initialize(const RenderDLBufferArg& arg, sead::Heap* pHeap,
                                                     sead::Heap* pTimestampHeap);
    /// Ended and given back (render_dl_buffer_delete, its table's slot 1)
    GUEST_CALL(render_dl_buffer_delete) void Delete();
};
static_assert(sizeof(RenderDLBuffer) == 0x158);

}  // namespace lyr

namespace driver {

/// A queue's flags (QueueSlot::flags)
enum class QueueSlotFlag : u16 {
    None = 0,
    Made = 1u << 0,                 // an NVN queue of its own (the settings' makesQueue)
    Flag1 = 1u << 1,                // (the fourth and the sixth queue's)
    WithPrimaryQueue = 1u << 2,     // made with the device's queue as its primary (and NVN's queue flag 4)
    QueueFlag4 = 1u << 3,           // NVN's queue flag 0x10
    NoFragmentInterlock = 1u << 4,  // NVN's queue flag 1 (the device's queue's)
    Always = 0x1d80,                // (bits 7, 8 and 10 to 12: always set)
    Kinds = 0x1e,                   // (bits 1 to 4: the queue's own)
};
NN_UTIL_ENUM_FLAGS(QueueSlotFlag)

/// One queue: its NVN queue, its lock, its two lists' arrays, its sizes
struct QueueSlot {
    NvnQueueObject* pQueue = nullptr;            // +0x00: the device's for the first
    nn::os::MutexType* pMutex = nullptr;         // +0x08: the device's queue lock for the first
    sead::PtrArray<void> lists[2] = {};          // +0x10: the frame's, by turns
    u8* pQueueMemory = nullptr;                  // +0x30
    s64 computeMemorySize = 0;                   // +0x38
    s64 commandMemorySize = 0;                   // +0x40
    s64 controlMemorySize = 0;                   // +0x48
    s64 queueMemorySize = 0;                     // +0x50
    QueueSlotFlag flags = QueueSlotFlag::None;   // +0x58
    u8 reserved5a[6] = {};
};
static_assert(NN_OFFSETOF(QueueSlot, pQueueMemory) == 0x30);
static_assert(NN_OFFSETOF(QueueSlot, flags) == 0x58);
static_assert(sizeof(QueueSlot) == 0x60);

/// A frame's sync event (agl::driver::QueueArray(SyncEvent)'s)
struct SyncEvent {
    NvnEventObject event;   // +0x00
    u8 state = 0;           // +0x40: 6 when made
    u8 reserved41[7] = {};
};
static_assert(sizeof(SyncEvent) == 0x48);

struct DriverQueues {
    static constexpr s32 QueueCount = 6;

    const void* pVtable = nullptr;                 // +0x000: the image's (driver_queues_destruct in slot 0)
    QueueSlot queues[QueueCount];                  // +0x008
    u8 reserved248[8] = {};
    lyr::RenderDLBuffer* pDLBuffer = nullptr;      // +0x250: when a queue is made
    u8 reserved258[8] = {};
    gsys::GpuTimestampSet* pTimestamps = nullptr;  // +0x260: six reports each, when there is a time stamp heap
    u8 reserved268[0x288 - 0x268] = {};
    nn::os::MutexType submitMutex;                 // +0x288
    u8 reserved2a8[8] = {};
    s32 syncEventCount = 0;                        // +0x2b0
    u8 reserved2b4[4] = {};
    SyncEvent* pSyncEvents = nullptr;              // +0x2b8
    NvnSyncObject fences[QueueCount];              // +0x2c0
    GPUMemBlockBase syncEventMemory;               // +0x440: the sync events' words (4 bytes each)
    u8 selected = 0;                               // +0x480: the settings' selects480 (bit 0: 0; else bit 1: 1)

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
};
static_assert(NN_OFFSETOF(DriverQueues, pDLBuffer) == 0x250);
static_assert(NN_OFFSETOF(DriverQueues, pTimestamps) == 0x260);
static_assert(NN_OFFSETOF(DriverQueues, submitMutex) == 0x288);
static_assert(NN_OFFSETOF(DriverQueues, syncEventCount) == 0x2b0);
static_assert(NN_OFFSETOF(DriverQueues, fences) == 0x2c0);
static_assert(NN_OFFSETOF(DriverQueues, syncEventMemory) == 0x440);
static_assert(NN_OFFSETOF(DriverQueues, selected) == 0x480);

}  // namespace driver
}  // namespace agl
