#pragma once

#include <cstddef>
#include <cstdint>

#include "nn/os/os_LightEvent.h"
#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_Tick.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_OffsetList.h"

// The engine's job queue: jobs made from a description and run by the queue's threads (work/handover/asset-loading.md,
// "Job queue")

namespace engine {

struct Job;
struct JobArg;
struct JobPool;
struct JobQueue;
struct JobThread;
struct JobTicket;

/// A queue's jobs of one priority: the first of them in the queue's list, and the event its threads wait on (0x40)
struct JobSlot {
    u8 unk00[8];
    Job* pHead;                       // +0x08: its first job in the queue's list, or null
    u8 unk10[0x30 - 0x10];
    nn::os::LightEventType event;     // +0x30: cleared when a job is put at the queue's end; signalled when idle
    u8 unk3c[0x40 - 0x3c];
};
static_assert(offsetof(JobSlot, pHead) == 0x08);
static_assert(offsetof(JobSlot, event) == 0x30);
static_assert(sizeof(JobSlot) == 0x40);

/// A level of a queue's threads: the threads it wakes, and the highest job priority it is for (0x28)
struct JobLevel {
    sead::Buffer<JobThread*> threads;   // +0x00
    sead::Buffer<JobThread*> unk10;     // +0x10: woken as well
    u8 threshold;                       // +0x20: a first job above it moves the level up
    u8 unk21[7];
};
static_assert(offsetof(JobLevel, unk10) == 0x10);
static_assert(offsetof(JobLevel, threshold) == 0x20);
static_assert(sizeof(JobLevel) == 0x28);

/// A queue thread's state, as the queue sees it
struct JobThreadState {
    u8 unk00;
    u8 isWaiting;   // +0x01: 1 while it waits for jobs (a wake is retried while it is)
};

/// The engine's threads that run a queue's jobs (sead::Thread's: a message queue, its quit message and state)
struct JobThread {
    static constexpr u64 Message_Wake = 1;          // what a queue sends its threads when a job is queued
    static constexpr s32 State_Quitting = 3;
    static constexpr s32 State_Terminated = 4;
    static constexpr u8 Flag_TakesNoWake = 1 << 6;  // flags
    static constexpr u8 Flag_Busy = 1 << 7;         // running a job

    const void* pVirtuals;
    u8 unk08[0x28 - 0x08];
    nn::os::LightMessageQueueType messages;   // +0x28
    u8 unk50[0xa0 - 0x50];
    u64 quitMessage;                          // +0xa0
    u32 id;                                   // +0xa8
    s32 state;                                // +0xac
    u8 unkb0[0xd4 - 0xb0];
    u8 flags;                                 // +0xd4
    u8 unkd5[3];
    Job* pJob;                                // +0xd8: the job it runs, or null
    u8 unke0[0x118 - 0xe0];
    JobQueue* pQueue;                         // +0x118: the queue whose jobs it runs

    /// Whether a wake would reach it: it takes wakes and has none (nor message 2 or 3, nor its quit message)
    /// pending (f_801c26c0)
    bool IsWakeable() const;
    /// Sends it the message, without blocking when blockType is 1 (virtual +0x10; the engine's: sead::Thread's);
    /// whether it was sent
    bool SendMessage(u64 message, s32 blockType);
};
static_assert(offsetof(JobThread, messages) == 0x28);
static_assert(offsetof(JobThread, quitMessage) == 0xa0);
static_assert(offsetof(JobThread, state) == 0xac);
static_assert(offsetof(JobThread, flags) == 0xd4);
static_assert(offsetof(JobThread, pJob) == 0xd8);
static_assert(offsetof(JobThread, pQueue) == 0x118);

/// What a queue is given a job with (the submit's: on its stack)
struct JobPush {
    u8 priority;
    Job* pJob;   // +0x08
};
static_assert(sizeof(JobPush) == 0x10);

/// A queue of jobs and the threads that run them; its lock is virtual (the engine's: a mutex at +0xb0)
struct JobQueue {
    static constexpr u8 Flag_GuardsThreads = 1 << 0;   // flags: its thread lists read under a second hold of its lock
    static constexpr u8 Flag_MovesLevel = 1 << 2;      // the threads' level follows the queue's first job

    const void* pVirtuals;
    u8 flags;                                  // +0x08
    s8 level;                                  // +0x09: the threads' level that runs jobs
    u8 nextThreshold;                          // +0x0a: the threshold of the level below, + 1 (0 at the lowest)
    u8 unk0b[0x10 - 0x0b];
    sead::Buffer<JobLevel> levels;             // +0x10
    sead::Buffer<JobThread*> threads;          // +0x20
    sead::Buffer<JobThreadState*> threadStates;   // +0x30: by thread
    u8 unk40[0x50 - 0x40];
    sead::OffsetList<Job> queued;              // +0x50: by priority, the highest first
    sead::Buffer<JobSlot> slots;               // +0x68: by priority
    u8 unk78[0x98 - 0x78];
    nn::os::LightEventType idleEvent;          // +0x98: cleared by a job queued; signalled when none is and no thread runs one

    /// Takes the queue's lock (virtual +0x20)
    void Lock();
    /// Lets the queue's lock go (virtual +0x28)
    void Unlock();
    /// The queue's first job (null when its count is not positive)
    Job* Front();
    /// Queues the job after the jobs of its priority (clamped to the slots) and above, marks it queued, moves the
    /// threads' level up when the first job's priority changed, and wakes the level's threads but this one; false
    /// when there is no job or it is in a list already (f_801b5b60)
    bool Push(const JobPush& push);
    /// Signals its idle event, when no thread is busy and none is queued, and each slot's that has no job and no
    /// thread on it (f_80036550)
    void Signal();
    /// Moves the threads' level (direction 1 up, 2 down) to the first job's; whether it moved; the next threshold
    /// follows the level (f_836e8be0)
    void MoveLevel(bool* pMoved, s32 direction);
    /// Wakes the level's threads but the given one (f_801bf3f0)
    void WakeThreads(s8 threadLevel, const JobThread* pExcept);
    /// Wakes the thread (when it is not the given one and waits) until it takes the wake or stops waiting (the
    /// queue's thread visitor's function, f_836e8e80; inlined in f_801b5b60)
    void WakeThread(JobThread* pThread, const JobThread* pExcept);
};
static_assert(offsetof(JobQueue, flags) == 0x08);
static_assert(offsetof(JobQueue, level) == 0x09);
static_assert(offsetof(JobQueue, nextThreshold) == 0x0a);
static_assert(offsetof(JobQueue, levels) == 0x10);
static_assert(offsetof(JobQueue, threads) == 0x20);
static_assert(offsetof(JobQueue, threadStates) == 0x30);
static_assert(offsetof(JobQueue, queued) == 0x50);
static_assert(offsetof(JobQueue, slots) == 0x68);
static_assert(offsetof(JobQueue, idleEvent) == 0x98);

/// A job's base (0x88 bytes; the jobs the queue makes are larger)
struct Job {
    static constexpr u8 State_Done = 1;       // state: 0 or 1 settled, State_Settling settling, the others busy
    static constexpr u8 State_Queued = 2;
    static constexpr u8 State_Running = 5;    // run by the thread pThread
    static constexpr u8 State_Settling = 6;
    static constexpr u8 Flag_Signals = 1 << 0;   // flags: its event signalled once it has run
    static constexpr u8 Flag_Synchronous = 1 << 1;   // its submit waits for it
    static constexpr u8 Flag_Waited = 1 << 2;    // a waiter cleared its event
    static constexpr u8 Flag_Ran = 1 << 3;
    static constexpr u8 Flag_Unk10 = 1 << 4;     // (its description's unk0a)

    const void* pVirtuals;
    u8 priority;                        // +0x08: its slot of the queue
    u8 flags;                           // +0x09
    u8 unk0a;
    u8 state;                           // +0x0b
    u8 unk0c[0x10 - 0x0c];
    void* pGroup;                       // +0x10: its description's
    u64 tag;                            // +0x18: given to its run listener
    JobQueue* pQueue;                   // +0x20: the queue that runs it
    JobThread* pThread;                 // +0x28: the thread that runs it
    u64 unk30;
    void* pRunListener;                 // +0x38: told once that it runs (its virtual function 0, a JobRunMessage)
    sead::ListNode queueNode;           // +0x40: in its queue's list (the queue's link offset)
    u8 unk50[0x70 - 0x50];
    nn::os::LightEventType doneEvent;   // +0x70: signalled once it has run
    u8 unk7c[0x80 - 0x7c];
    const char* pName;                  // +0x80

    /// Fills the job from the description (virtual +0x28)
    void Fill(const JobArg& arg);
};
static_assert(offsetof(Job, state) == 0x0b);
static_assert(offsetof(Job, pGroup) == 0x10);
static_assert(offsetof(Job, pQueue) == 0x20);
static_assert(offsetof(Job, pThread) == 0x28);
static_assert(offsetof(Job, pRunListener) == 0x38);
static_assert(offsetof(Job, queueNode) == 0x40);
static_assert(offsetof(Job, doneEvent) == 0x70);
static_assert(offsetof(Job, pName) == 0x80);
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

/// An engine event (0x30; a job's +0x50 is one, its doneEvent its event): its light event at +0x20
struct JobEvent {
    u8 unk00[0x20];
    nn::os::LightEventType event;   // +0x20
    u8 unk2c[0x30 - 0x2c];

    /// Waits for the event at most the ticks given; whether it was signalled (f_80d98ff0)
    bool TimedWait(nn::os::Tick ticks);
};
static_assert(offsetof(JobEvent, event) == 0x20);
static_assert(sizeof(JobEvent) == 0x30);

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
    u8 unk7c[0x80 - 0x7c];
    JobEvent takeEvent;                       // +0x80: waited on 1 ms at a time while none of the side's jobs has run
    sead::OffsetList<PoolJob> lists[2];       // +0xb0
    s32 jobCount;                             // +0xe0: its jobs (none: the submit makes none)

    /// The list of the side (one past both: the first)
    sead::OffsetList<PoolJob>& List(u8 listSide) { return lists[listSide < 2 ? listSide : 0]; }
    /// Takes a job that has run off the list jobs are taken from; when that is empty the sides flip until one has
    /// jobs, waiting for a job given back (inlined in f_801b5590)
    PoolJob* Take();
    /// Gives the job back: on the list of the other side, the event signalled (f_801b6120; inlined in f_8002f420)
    void Return(PoolJob& job);
};
static_assert(offsetof(JobPool, side) == 0x01);
static_assert(offsetof(JobPool, returnMutex) == 0x30);
static_assert(offsetof(JobPool, returnedEvent) == 0x70);
static_assert(offsetof(JobPool, takeEvent) == 0x80);
static_assert(offsetof(JobPool, lists) == 0xb0);
static_assert(offsetof(JobPool, jobCount) == 0xe0);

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
    u8 signals = 1;               // +0x08: its job signals its event once it has run (as a waited one does)
    u8 isWaited = 1;              // +0x09: the submit returns once the job has run
    u8 unk0a = 0;                 // +0x0a: the job's flag Flag_Unk10
    u8 priority = 0;              // +0x0b
    u8 unk0c[4] = {};
    JobThread* pThread = nullptr;    // +0x10: the thread whose queue runs it, when pQueue is null
    JobQueue* pQueue = nullptr;      // +0x18: (the submit sets it from pThread)
    void* pGroup = nullptr;          // +0x20: the job's
    u64 tag = 0;                     // +0x28: the job's
    void* pRunListener = nullptr;    // +0x30: the job's
    u64 unk38 = 0;                   // +0x38: the job's unk30
    const char* pName = nullptr;     // +0x40
};
static_assert(offsetof(JobArg, priority) == 0x0b);
static_assert(offsetof(JobArg, pThread) == 0x10);
static_assert(offsetof(JobArg, pGroup) == 0x20);
static_assert(offsetof(JobArg, tag) == 0x28);
static_assert(offsetof(JobArg, pName) == 0x40);
static_assert(sizeof(JobArg) == 0x48);

/// A job to run: its description and the ticket that waits for it
struct JobSubmit {
    Job* pJob = nullptr;                // a job to fill, else one the pool gives (and the submit clears again)
    JobArg* pArg = nullptr;             // +0x08
    JobTicket* pTicket = nullptr;       // +0x10: a ticket the job is tied to
};
static_assert(sizeof(JobSubmit) == 0x18);

/// Fills the job (or one taken from the pool) from its description, ties it to the ticket and queues it; a waited
/// one has run on return (run here when this thread is one of its queue's). A job that cannot be queued goes back on
/// the pool when the pool gave it (f_801b5590)
void SubmitJob(JobPool* pPool, JobSubmit& submit);

// ---- engine calls ----

/// Runs the job (its virtual function +0x48)
void RunJob(Job& job);
/// Tells the job's run listener (its virtual function 0)
void TellRunListener(void* pListener, JobRunMessage& message);
/// Runs the job on the queue thread (the waited job of a submit on that thread; f_801aee20, the worker's)
void RunJobOnThread(Job& job, JobThread& thread);
/// The job as a pool's job, or null (its class check: virtual function 0)
PoolJob* CastPoolJob(Job* pJob);

}  // namespace engine
