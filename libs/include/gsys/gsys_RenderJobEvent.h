#pragma once

#include "nn/os/os_Mutex.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_OffsetList.h"

// The events the render pipeline's listeners are told of, and the lists of who is told.

namespace gsys {

class RenderPipeline;
struct RmViewRecord;

/// A job of the frame
struct FrameJobEvent {
    RenderPipeline* pPipeline = nullptr;   // +0x00
    u32 stage = 0;                         // +0x08
    u32 listenerId = 0;                    // +0x0c: RenderPipelineListener::id
    s32 index = 0;                         // +0x10
};

/// A job of a view
struct ViewJobEvent {
    RenderPipeline* pPipeline = nullptr;   // +0x00
    RmViewRecord* pView = nullptr;         // +0x08
    u32 stage = 0;                         // +0x10
    u32 listenerId = 0;                    // +0x14
    u32 index = 0;                         // +0x18
};

template <typename Event>
struct JobEventHandler {
    u64 unk00 = 0;
    sead::AnyDelegate1<Event&> callback;   // +0x08
    sead::ListNode node;                   // (its place is the list's)
};

/// Who is told of an event, in order
template <typename Event>
struct JobEventHandlerList {
    /// Tells every handler, with the list locked
    void Tell(Event& event) {
        nn::os::LockMutex(&mutex);
        for (JobEventHandler<Event>* pHandler : handlers) pHandler->callback.invoke(event);
        nn::os::UnlockMutex(&mutex);
    }

    u64 unk00 = 0;
    sead::OffsetList<JobEventHandler<Event>> handlers{};   // +0x08
    nn::os::MutexType mutex;                               // +0x20
    u8 reserved40[0x10] = {};
};
static_assert(sizeof(JobEventHandlerList<FrameJobEvent>) == 0x50);

/// The events' lists, one per core (engine globals)
constexpr u32 kJobEventCoreCount = 6;
JobEventHandlerList<FrameJobEvent>* GetFrameJobHandlers();
JobEventHandlerList<ViewJobEvent>* GetViewJobHandlers();

}  // namespace gsys
