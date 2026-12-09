#pragma once

#include <cstddef>
#include <cstdint>

#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_OffsetList.h"

// The engine's job queue: jobs made from a description and run by the queue's threads (work/handover/asset-loading.md,
// "Job queue")

namespace engine {

struct Job;
struct JobPool;
struct JobTicket;

/// A queue's jobs of one priority: the first of them in the queue's list, and the event its threads wait on (0x40)
struct JobSlot {
    u8 unk00[8];
    Job* pHead;                       // +0x08: its first job in the queue's list, or null
    u8 unk10[0x30 - 0x10];
    nn::os::LightEventType event;     // +0x30
    u8 unk3c[0x40 - 0x3c];
};
static_assert(offsetof(JobSlot, pHead) == 0x08);
static_assert(offsetof(JobSlot, event) == 0x30);
static_assert(sizeof(JobSlot) == 0x40);

/// A queue of jobs and the threads that run them (mostly not ported); its lock is virtual (the engine's: a mutex at
/// +0xb0)
struct JobQueue {
    static constexpr u8 Flag_MovesLevel = 1 << 2;   // flags: the threads' level follows the queue's first job

    const void* pVirtuals;
    u8 flags;                          // +0x08
    u8 level;                          // +0x09: the threads' level that runs jobs
    u8 unk0a[0x50 - 0x0a];
    sead::OffsetList<Job> queued;      // +0x50: by priority
    u32 slotCount;                     // +0x68
    u8 unk6c[4];
    JobSlot* pSlots;                   // +0x70: by priority

    /// Takes the queue's lock (virtual +0x20)
    void Lock();
    /// Lets the queue's lock go (virtual +0x28)
    void Unlock();
    /// Signals its idle event, when no thread is busy and none is queued, and each slot's that has no job and no
    /// thread on it (f_80036550; an engine call)
    void Signal();
    /// Moves the threads' level (direction 1 up, 2 down) to the first job's; whether it moved (f_836e8be0; an engine
    /// call)
    void MoveLevel(bool* pMoved, s32 direction);
    /// Wakes the level's threads but this one (f_801bf3f0; an engine call)
    void WakeThreads(u8 threadLevel, uintptr_t thread);
};
static_assert(offsetof(JobQueue, flags) == 0x08);
static_assert(offsetof(JobQueue, level) == 0x09);
static_assert(offsetof(JobQueue, queued) == 0x50);
static_assert(offsetof(JobQueue, slotCount) == 0x68);
static_assert(offsetof(JobQueue, pSlots) == 0x70);

/// A job's base (0x88 bytes; the jobs the queue makes are larger)
struct Job {
    static constexpr u8 State_Done = 1;       // state: 0 or 1 settled, State_Settling settling, the others busy
    static constexpr u8 State_Queued = 2;
    static constexpr u8 State_Settling = 6;
    static constexpr u8 Flag_Signals = 1 << 0;   // flags: its event signalled once it has run
    static constexpr u8 Flag_Waited = 1 << 2;    // a waiter cleared its event
    static constexpr u8 Flag_Ran = 1 << 3;

    const void* pVirtuals;
    u8 priority;                        // +0x08: its slot of the queue
    u8 flags;                           // +0x09
    u8 unk0a;
    u8 state;                           // +0x0b
    u8 unk0c[0x18 - 0x0c];
    u64 tag;                            // +0x18: given to its run listener
    JobQueue* pQueue;                   // +0x20: the queue that runs it
    u64 unk28;
    u64 unk30;
    void* pRunListener;                 // +0x38: told once that it runs (its virtual function 0, a JobRunMessage)
    u8 unk40[0x70 - 0x40];
    nn::os::LightEventType doneEvent;   // +0x70: signalled once it has run
    u8 unk7c[0x88 - 0x7c];
};
static_assert(offsetof(Job, state) == 0x0b);
static_assert(offsetof(Job, pQueue) == 0x20);
static_assert(offsetof(Job, pRunListener) == 0x38);
static_assert(offsetof(Job, doneEvent) == 0x70);
static_assert(sizeof(Job) == 0x88);

/// What a job's run listener is told (the engine's message class: virtual function 0 its cast, 1 its description)
struct JobRunMessage {
    struct Info {
        u64 tag;          // the job's
        u16 unk08 = 0;
    };

    const void* pVirtuals;
    Job* pJob;            // +0x08
    Info* pInfo;          // +0x10
};
static_assert(sizeof(JobRunMessage) == 0x18);

/// The class table of JobRunMessage
__attribute__((weak)) extern const u8 s_JobRunMessageVirtuals[];

/// Waits until the job has run: one still queued is run here, its queue signalled; one running is waited on (its
/// event) (f_80036920)
void WaitJob(Job& job);

/// A job of a pool (made from a description): back on its pool once its ticket has settled
struct PoolJob : Job {
    JobPool* pPool;        // +0x88
    JobTicket* pTicket;    // +0x90: the ticket it is tied to, while it is

    /// Unties the job from its ticket under its queue's lock; a settled ticket's job goes back on its pool (f_8002f420)
    void Release();
};
static_assert(offsetof(PoolJob, pPool) == 0x88);
static_assert(offsetof(PoolJob, pTicket) == 0x90);

/// The jobs made from descriptions (the resource manager's +0x190): taken from the list of its side, given back on
/// the other's
struct JobPool {
    u8 unk00;
    u8 side;                                  // +0x01: the list the jobs are taken from
    u8 unk02[0x10 - 0x02];
    nn::os::MutexType takeMutex;              // +0x10
    nn::os::MutexType returnMutex;            // +0x30
    u8 unk50[0x70 - 0x50];
    nn::os::LightEventType returnedEvent;     // +0x70: a job given back
    u8 unk7c[0xb0 - 0x7c];
    sead::OffsetList<PoolJob> lists[2];       // +0xb0

    /// Gives the job back: on the list of the other side, the event signalled (f_801b6120; inlined in f_8002f420)
    void Return(PoolJob& job);
};
static_assert(offsetof(JobPool, side) == 0x01);
static_assert(offsetof(JobPool, returnMutex) == 0x30);
static_assert(offsetof(JobPool, returnedEvent) == 0x70);
static_assert(offsetof(JobPool, lists) == 0xb0);

/// A wait for a pool's job (a handle's +0x10): the submit ties them (state pending, one waiter); the last waiter lets
/// the job go
struct JobTicket {
    static constexpr s32 State_Pending = 1;
    static constexpr s32 State_Done = 2;
    static constexpr s32 State_Failed = 3;

    s32 state;
    s32 waiters;           // +0x04
    PoolJob* pJob;         // +0x08: the job, while there is one
    JobQueue* pQueue;      // +0x10: its queue

    /// Waits until the job has run (running the queue's jobs meanwhile), then lets it go as Release does (f_8071e280)
    void Wait();
    /// Waits until the job has signalled that it ran, then lets it go as Release does (f_801b27a0)
    bool WaitDone();
    /// Under the queue's lock, one waiter less; the last lets the job go (f_80d99030)
    void Release();
};
static_assert(offsetof(JobTicket, pJob) == 0x08);
static_assert(offsetof(JobTicket, pQueue) == 0x10);
static_assert(sizeof(JobTicket) == 0x18);

/// What the queue makes a job from (the engine's job description classes; the queue copies it)
struct JobArg {
    const void* pVirtuals = nullptr;
    u8 unk08 = 1;
    u8 isWaited = 1;              // +0x09: the submit returns once the job has run
    u8 unk0a = 0;
    u8 priority = 0;              // +0x0b
    u8 unk0c[4] = {};
    const void* pThread = nullptr;   // +0x10: the thread whose queue runs it, when pQueue is null
    JobQueue* pQueue = nullptr;      // +0x18
    void* pGroup = nullptr;          // +0x20
    u64 unk28 = 0;
    u64 unk30 = 0;
    u64 unk38 = 0;
    const char* pName = nullptr;     // +0x40
};
static_assert(offsetof(JobArg, priority) == 0x0b);
static_assert(offsetof(JobArg, pThread) == 0x10);
static_assert(offsetof(JobArg, pGroup) == 0x20);
static_assert(offsetof(JobArg, pName) == 0x40);
static_assert(sizeof(JobArg) == 0x48);

/// A job to run: its description and the ticket that waits for it
struct JobSubmit {
    Job* pJob = nullptr;                // a job to fill, else one the queue makes
    const JobArg* pArg = nullptr;       // +0x08
    JobTicket* pTicket = nullptr;       // +0x10: a ticket the job is tied to
};
static_assert(sizeof(JobSubmit) == 0x18);

// ---- engine calls (not ported: the job queue) ----

/// Makes (or fills) the job from its description and queues it; a waited one has run on return (f_801b5590)
void SubmitJob(JobPool* pPool, JobSubmit& submit);
/// Runs the job (its virtual function +0x48)
void RunJob(Job& job);
/// Tells the job's run listener (its virtual function 0)
void TellRunListener(void* pListener, JobRunMessage& message);

}  // namespace engine
