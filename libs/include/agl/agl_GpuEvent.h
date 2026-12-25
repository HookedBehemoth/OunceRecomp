#pragma once

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

// The events a list waits on and a job signals on the GPU

namespace agl {

/// GpuEventManager::Job::flags
enum class GpuEventJobFlag : u16 {
    None = 0,
    SignalsEvents = 1u << 7,
    UsesEvents = 1u << 8,
};
NN_UTIL_ENUM_FLAGS(GpuEventJobFlag)

/// The render manager's events
struct GpuEventManager {
    static constexpr u16 Flag_NoSignals = 1u << 1;
    static constexpr u16 Flag_NoEvents = 1u << 4;
    static constexpr s32 JobCount = 6;

    /// An NVN event (its value is in GPU memory)
    /// (the game gives each event 0x48 bytes)
    using Event = NvnObjectStorage<NvnEventObject, 0x48>;
    static_assert(sizeof(Event) == 0x48);

    /// A kind of work the GPU runs beside the graphics lists
    struct Job {
        void* pQueue = nullptr;   // null: the kind has none
        u8 reserved08[0x50] = {};
        GpuEventJobFlag flags = GpuEventJobFlag::None;            // +0x58
        u8 reserved5a[6] = {};
    };
    static_assert(sizeof(Job) == 0x60);

    u8 reserved000[0x30] = {};
    Job jobs[JobCount] = {};      // +0x030: by DrawHolder::jobKind
    u8 reserved270[2] = {};
    u16 flags = 0;                // +0x272: Flag_*
    u8 reserved274[0x2d0 - 0x274] = {};
    s32 eventsTaken = 0;          // +0x2d0
    u8 reserved2d4[4] = {};
    u32 eventCount = 0;           // +0x2d8: an index at or past it is event 0
    u8 reserved2dc[4] = {};
    Event* pEvents = nullptr;     // +0x2e0

    static GpuEventManager& Get() { return reinterpret_cast<GpuEventManager&>(GetRenderManager()); }
    /// The value the next event is signalled with
    static s32 TakeValue();
    s32 TakeEvent();
    /// The list waits for the value (nothing when the holder's kind of work uses no events)
    void Wait(DrawHolder& holder, u16 event, u32 value) const;
    /// The list signals the event with the value (nothing when the holder's kind of work signals none)
    void Signal(DrawHolder& holder, u16 event, u32 value) const;
};
static_assert(NN_OFFSETOF(GpuEventManager, jobs) == 0x30);
static_assert(NN_OFFSETOF(GpuEventManager, flags) == 0x272);
static_assert(NN_OFFSETOF(GpuEventManager, eventsTaken) == 0x2d0);
static_assert(NN_OFFSETOF(GpuEventManager, pEvents) == 0x2e0);

/// An event of the frame between two lists: its number and value are taken by whoever comes first
struct ListEvent {
    static constexpr s16 NoEvent = -1;

    u8 reserved00[8] = {};
    u32 frame = 0;                  // +0x08: the frame it was begun in
    u32 value = 0;                  // +0x0c
    s16 index = NoEvent;            // +0x10
    u8 reserved12[6] = {};
    nn::os::MutexType mutex;        // +0x18

    /// Its number and value are to be taken again
    void Begin();
    bool IsOfThisFrame() const;
    GUEST_REPLACE(list_event_signal) void Signal(DrawHolder& holder);
    GUEST_REPLACE(list_event_wait) void Wait(DrawHolder& holder);

private:
    void Take();
};
static_assert(NN_OFFSETOF(ListEvent, frame) == 0x08);
static_assert(NN_OFFSETOF(ListEvent, value) == 0x0c);
static_assert(NN_OFFSETOF(ListEvent, index) == 0x10);
static_assert(NN_OFFSETOF(ListEvent, mutex) == 0x18);
static_assert(sizeof(ListEvent) == 0x38);

}  // namespace agl
