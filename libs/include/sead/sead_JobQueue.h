#pragma once

#include "nn/os/os_LightEvent.h"
#include "nn/types.h"

namespace sead {

class Heap;
struct Job;

/// sead::Event (0x30 bytes): a disposer and a light event
struct Event {
    /// Not signalled; the disposer of the heap that holds it
    void Construct(bool clearsByHand);

    u8 disposer[0x20];                  // +0x00: a sead::IDisposer, of the event's class
    nn::os::LightEventType event;       // +0x20
    u8 reserved2c[4];
};
static_assert(sizeof(Event) == 0x30);

/// sead's queue of jobs in an array of its own (FixedSizeJQ), which the workers of a job manager take from: the frame's
/// phases' (gsys::SystemSettings::queue) and the layer renderer's
struct JobQueue {
    static constexpr s32 CoreCount = 6;

    /// What was last done with it
    enum class Status : s32 { None = 0, SetUp = 1, Pushed = 3, Cleared = 5, Begun = 6 };

    /// Empty, without memory: eight jobs at a time for each core (the image's table)
    void Construct();
    /// Its array of the capacity on the heap (null: the thread's current heap), under its lock
    void Initialize(s32 newCapacity, Heap* pHeap);
    /// No jobs, for the next frame's
    void Clear();
    /// The same number of jobs at a time for every core
    void SetGranularity(u32 count);

    const void* pVirtuals;              // +0x00: the image's
    const char* pName;                  // +0x08
    u32 syncType;                       // +0x10
    u32 lock;                           // +0x14: 1: held (a spin lock)
    u32 coreMask;                       // +0x18
    u8 reserved1c[4];
    Event finished;                     // +0x20
    u32 granularity[CoreCount];         // +0x50: the jobs a core takes at once
    u32 coreEnabled[CoreCount];         // +0x68
    u32 finishedCount;                  // +0x80
    Status status;                      // +0x84
    const char* pDescription;           // +0x88
    s32 capacity;                       // +0x90
    u8 reserved94[4];
    Job** ppJobs;                       // +0x98
    u32 pushedCount;                    // +0xa0
    u32 takenCount;                     // +0xa4
};
static_assert(NN_OFFSETOF(JobQueue, finished) == 0x20);
static_assert(NN_OFFSETOF(JobQueue, granularity) == 0x50);
static_assert(NN_OFFSETOF(JobQueue, status) == 0x84);
static_assert(NN_OFFSETOF(JobQueue, capacity) == 0x90);
static_assert(sizeof(JobQueue) == 0xa8);

}  // namespace sead
