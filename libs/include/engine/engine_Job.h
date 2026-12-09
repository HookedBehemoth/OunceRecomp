#pragma once

#include <cstddef>

#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_OffsetList.h"

// The engine's job queue: jobs made from a description and run by the queue's threads (work/handover/asset-loading.md,
// "Job queue")

namespace engine {

/// A queue of jobs and the threads that run them (not ported); its lock is virtual (the engine's: a mutex at +0xb0)
struct JobQueue {
    /// Takes the queue's lock (virtual +0x20)
    void Lock();
    /// Lets the queue's lock go (virtual +0x28)
    void Unlock();
};

struct JobPool;
struct JobTicket;

/// A job's base (0x88 bytes; the jobs the queue makes are larger)
struct Job {
    static constexpr u8 State_Done = 1;       // state: 0 or 1 settled, State_Settling settling, the others busy
    static constexpr u8 State_Settling = 6;

    const void* pVirtuals;
    u8 unk08[3];
    u8 state;                           // +0x0b
    u8 unk0c[0x20 - 0x0c];
    JobQueue* pQueue;                   // +0x20: the queue that runs it
    u8 unk28[0x70 - 0x28];
    nn::os::LightEventType doneEvent;   // +0x70: signalled once it has run
    u8 unk7c[0x88 - 0x7c];
};
static_assert(offsetof(Job, state) == 0x0b);
static_assert(offsetof(Job, pQueue) == 0x20);
static_assert(offsetof(Job, doneEvent) == 0x70);
static_assert(sizeof(Job) == 0x88);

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

    /// Gives the job back: on the list of the other side, the event signalled (f_8002f420)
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
/// Waits until the job has run, running the queue's jobs meanwhile (f_80036920)
void WaitJob(Job& job);

}  // namespace engine
