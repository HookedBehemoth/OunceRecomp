#pragma once

#include "engine/engine_Boundary.h"
#include <cstddef>
#include <cstdint>

#include "nn/os/os_Atomic.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_MessageQueue.h"
#include "nn/os/os_Tick.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_MemberFunction.h"
#include "sead/sead_OffsetList.h"

// The engine's job queue: jobs made from a description and run by the queue's threads

namespace engine {

struct Job;
struct JobArg;
struct JobDoneListener;
struct JobGroup;
struct JobPool;
struct JobQueue;
struct JobRunListener;
struct JobThread;
struct JobTicket;

/// JobSlot::flags
enum class JobSlotFlag : u8 {
    None = 0,
    Held = 1u << 0,   // its jobs are not taken
};
NN_UTIL_ENUM_FLAGS(JobSlotFlag)

/// A queue's jobs of one priority: the first of them in the queue's list, and the event its threads wait on (0x40)
struct JobSlot {
    JobSlotFlag flags;
    u8 reserved01[7];
    Job* pHead;                       // +0x08: its first job in the queue's list, or null
    u8 reserved10[0x30 - 0x10];
    nn::os::LightEventType event;     // +0x30: cleared when a job is put at the queue's end; signalled when idle
    u8 reserved3c[0x40 - 0x3c];
};
static_assert(NN_OFFSETOF(JobSlot, pHead) == 0x08);
static_assert(NN_OFFSETOF(JobSlot, event) == 0x30);
static_assert(sizeof(JobSlot) == 0x40);

/// A level of a queue's threads: the threads it wakes, and the highest job priority it is for (0x28)
struct JobLevel {
    sead::Buffer<JobThread*> threads;   // +0x00
    sead::Buffer<JobThread*> alsoWoken;   // +0x10: woken with the level's threads
    u8 threshold;                       // +0x20: a first job above it moves the level up
    u8 reserved21[7];
};
static_assert(NN_OFFSETOF(JobLevel, alsoWoken) == 0x10);
static_assert(NN_OFFSETOF(JobLevel, threshold) == 0x20);
static_assert(sizeof(JobLevel) == 0x28);

/// A queue thread's state, as the queue sees it
struct JobThreadState {
    u8 level;       // its level of the queue's (it takes jobs while that is the queue's level)
    u8 isActive;    // +0x01: 1 while it takes jobs (a wake is retried while it is)
    u8 isPaired;    // +0x02: 1 while it runs a job of JobFlag::Paired with its partner active
    s8 partner;     // +0x03: the index of the thread made active with it (none: negative)
};
static_assert(sizeof(JobThreadState) == 4);

/// The messages a queue thread's loop knows (its quit message aside)
enum class JobThreadMessage : u64 {
    Wake = 1,      // what a queue sends its threads when a job is queued
    Pause = 2,     // its loop stops and takes no jobs until Resume
    Resume = 3,
    Physics = 4,   // a resource thread's: the physics system's member told, then physicsEvent signalled
};

/// A queue thread's state word (JobThread::state; the engine's sead::Thread's)
enum class JobThreadRunState : s32 {
    Quitting = 3,
    Terminated = 4,
};

/// JobThread::flags
enum class JobThreadFlag : u8 {
    None = 0,
    Paused = 1u << 3,
    Calculating = 1u << 5,   // in its loop
    TakesNoWake = 1u << 6,   // it looks at the queue again without a wake
    Busy = 1u << 7,          // running a job
};
NN_UTIL_ENUM_FLAGS(JobThreadFlag)

/// The engine's threads that run a queue's jobs (sead::Thread's: a message queue, its quit message and state); their
/// virtual functions are the game's
struct GUEST_CLASS(vt_job_thread, vt_res_thread) JobThread {
    const void* pVirtuals;
    u8 reserved08[0x28 - 0x08];
    nn::os::LightMessageQueueType messages;   // +0x28
    u8 reserved50[0xa0 - 0x50];
    u64 quitMessage;                          // +0xa0
    u32 id;                                   // +0xa8
    JobThreadRunState state;                  // +0xac
    u8 reservedb0[0xd4 - 0xb0];
    JobThreadFlag flags;                      // +0xd4
    u8 reservedd5;
    s8 marksJobs;                             // +0xd6: positive: its jobs run with JobRunFlag::OnMarkedThread set
    u8 reservedd7;
    Job* pJob;                                // +0xd8: the job it runs, or null
    s32 yieldInterval;                        // +0xe0: its loop yields after that many jobs (none: not positive)
    u8 reservede4[0x108 - 0xe4];
    nn::os::LightEventType pauseEvent;        // +0x108: signalled when it pauses or resumes
    u8 reserved114[0x118 - 0x114];
    JobQueue* pQueue;                         // +0x118: the queue whose jobs it runs

    /// Its loop (sead::Thread's calc): pauses and resumes on JobThreadMessage::Pause and Resume; else runs the queue's
    /// jobs (each taken, run, completed and settled under the queue's lock) until there is none, a pause or its quit
    GUEST_REPLACE(thread_general_format_calc) /// message is pending (f_836e9140; inlined with the job's functions devirtualized in thread_resource_calc)
    void Calc(u64 message);

    /// Whether a wake would reach it: it takes wakes and has none (nor message 2 or 3, nor its quit message)
    GUEST_REPLACE(job_thread_is_wakeable) /// pending (f_801c26c0)
    bool IsWakeable() const;
    /// Sends it the message, without blocking when blockType is 1 (the engine's: sead::Thread's, SendThreadMessage,
    /// which the engine's code runs inline when the table has it); whether it was sent
    GUEST_VIRTUAL_DEFAULT(0x10, sead_thread_send_message, SendThreadMessage) bool SendMessage(u64 message, s32 blockType);
    /// sead::Thread's send: none of message 0, while it quits or has terminated, nor of its quit message; else put
    /// on its message queue, waiting for room unless blockType is nonzero (then whether there was room)
    GUEST_REPLACE(sead_thread_send_message) /// (sead_thread_send_message)
    bool SendThreadMessage(u64 message, s32 blockType);
};
static_assert(NN_OFFSETOF(JobThread, messages) == 0x28);
static_assert(NN_OFFSETOF(JobThread, quitMessage) == 0xa0);
static_assert(NN_OFFSETOF(JobThread, state) == 0xac);
static_assert(NN_OFFSETOF(JobThread, flags) == 0xd4);
static_assert(NN_OFFSETOF(JobThread, marksJobs) == 0xd6);
static_assert(NN_OFFSETOF(JobThread, pJob) == 0xd8);
static_assert(NN_OFFSETOF(JobThread, yieldInterval) == 0xe0);
static_assert(NN_OFFSETOF(JobThread, pauseEvent) == 0x108);
static_assert(NN_OFFSETOF(JobThread, pQueue) == 0x118);

/// What a resource thread's message 4 tells (the physics system's member +0x10); its virtual function is the game's
struct GUEST_CLASS(vt_phys_resource_member) PhysicsResourceMember {
    /// Told on a resource thread: the physics world's work for the thread done under its lock (+0x48, +0x50); whether
    /// it did any
    GUEST_VIRTUAL(0x20) bool TellResourceThread();
};

/// The physics system the engine keeps (engine::pPhysicsSystem, engine_Calls.h; gsys's PhysicsWorld is its object): a
/// resource thread's message 4 tells its member +0x10
struct PhysicsSystem {
    u8 reserved00[0x10];
    PhysicsResourceMember* pUnk10;   // +0x10: told by a resource thread's message 4
};

/// The resource system's threads ("Resource Control", "Resource Memory", "ARes Loading"): a queue thread with a
/// message of its own
struct ResourceThread : JobThread {
    u8 reserved120[0x140 - 0x120];
    nn::os::LightEventType physicsEvent;   // +0x140

    GUEST_REPLACE(thread_resource_calc) /// Its loop: JobThreadMessage::Physics handled here, else JobThread::Calc (thread_resource_calc)
    void Calc(u64 message);
};
static_assert(NN_OFFSETOF(ResourceThread, physicsEvent) == 0x140);

/// What a queue is given a job with (the submit's: on its stack)
struct JobPush {
    u8 priority;
    Job* pJob;   // +0x08
};
static_assert(sizeof(JobPush) == 0x10);

/// JobQueue::flags
enum class JobQueueFlag : u8 {
    None = 0,
    GuardsThreads = 1u << 0,   // its thread lists read under a second hold of its lock
    MovesLevel = 1u << 2,      // the threads' level follows the queue's first job
};
NN_UTIL_ENUM_FLAGS(JobQueueFlag)

/// A queue of jobs and the threads that run them; its lock is virtual (the engine's: a mutex at +0xb0)
struct GUEST_CLASS(vt_job_queue) JobQueue {
    const void* pVirtuals;
    JobQueueFlag flags;                        // +0x08
    s8 level;                                  // +0x09: the threads' level that runs jobs
    u8 nextThreshold;                          // +0x0a: the threshold of the level below, + 1 (0 at the lowest)
    u8 reserved0b[0x10 - 0x0b];
    sead::Buffer<JobLevel> levels;             // +0x10
    sead::Buffer<JobThread*> threads;          // +0x20
    sead::Buffer<JobThreadState*> threadStates;   // +0x30: by thread
    u8 reserved40[0x50 - 0x40];
    sead::OffsetList<Job> queued;              // +0x50: by priority, the highest first
    sead::Buffer<JobSlot> slots;               // +0x68: by priority
    u8 reserved78[0x98 - 0x78];
    nn::os::LightEventType idleEvent;          // +0x98: cleared by a job queued; signalled when none is and no thread runs one
    u8 reserveda4[0xa8 - 0xa4];
    void* pPicker;                             // +0xa8: a picker among the first slot's jobs: none (every queue the game makes
                                               //  copies null from its description, f_8103a5c0), so a thread takes the first
    nn::os::MutexType mutex;                   // +0xb0: the engine's queue's lock

    /// Takes the queue's lock (the engine's: LockOwn, which the engine's code runs inline when the table has it)
    GUEST_VIRTUAL_DEFAULT(0x20, job_queue_lock_own, LockOwn) void Lock();
    /// Lets the queue's lock go (the engine's: UnlockOwn, the same)
    GUEST_VIRTUAL_DEFAULT(0x28, job_queue_unlock_own, UnlockOwn) void Unlock();
    GUEST_REPLACE(job_queue_lock_own) /// The engine's queue's lock: its mutex (job_queue_lock_own)
    void LockOwn();
    GUEST_REPLACE(job_queue_unlock_own) /// Lets it go (job_queue_unlock_own)
    void UnlockOwn();
    /// The queue's first job (null when its count is not positive)
    Job* Front();
    /// Queues the job after the jobs of its priority (clamped to the slots) and above, marks it queued, moves the
    /// threads' level up when the first job's priority changed, and wakes the level's threads but this one; false
    GUEST_REPLACE(job_queue_push) /// when there is no job or it is in a list already (f_801b5b60)
    bool Push(const JobPush& push);
    /// Signals its idle event, when no thread is busy and none is queued, and each slot's that has no job and no
    GUEST_REPLACE(job_queue_signal) /// thread on it (f_80036550)
    void Signal();
    /// Moves the threads' level (direction 1 up, 2 down) to the first job's; whether it moved; the next threshold
    GUEST_REPLACE(job_queue_move_level) /// follows the level (f_836e8be0)
    void MoveLevel(bool* pMoved, s32 direction);
    GUEST_REPLACE(job_queue_wake_threads) /// Wakes the level's threads but the given one (f_801bf3f0)
    void WakeThreads(s8 threadLevel, const JobThread* pExcept);
    /// Wakes the thread (when it is not the given one and waits) until it takes the wake or stops waiting (the
    /// queue's thread visitor's function, f_836e8e80; inlined in f_801b5b60)
    void WakeThread(JobThread* pThread, const JobThread* pExcept);
    GUEST_REPLACE(job_queue_wake_thread_index) /// The same, the thread's index given (f_801c2630)
    void WakeThread(JobThread* pThread, s32 index, const JobThread* pExcept);
    GUEST_REPLACE(job_queue_wake_thread_at) /// Wakes the thread of the index but the given one (f_801be320)
    void WakeThreadAt(u32 index, const JobThread* pExcept);
    /// The job a thread takes: the first of the highest priority with jobs (or the picker's among them), unless it
    /// is below the next threshold or the thread is not on the queue's level; taken off the queue (state taken). No
    GUEST_REPLACE(job_queue_take) /// job queued and no thread busy: the idle event signalled (f_801bf890)
    void TakeJob(Job** ppJob, const JobThread* pThread);
    /// After a thread took the job (or none): the thread paired with its partner for a job of JobFlag::Paired (the
    /// partner's index given back) or unpaired, the level's threshold raised to the job's priority, then the level
    GUEST_REPLACE(job_queue_on_taken) /// moved down (f_801bf640)
    void OnJobTaken(bool* pMoved, s32* pPartner, Job* pJob, const JobThread* pThread);
    /// After a thread ran a job of the priority: the thread unpaired unless the first job is of JobFlag::Paired; the
    /// thread's level's threshold, when it was that priority, set to the highest of its threads' running jobs (none:
    GUEST_REPLACE(job_queue_on_ran) /// 0xff); then the level moved up (f_801be400)
    void OnJobRan(bool* pMoved, u8 priority, const JobThread* pThread);

private:
    /// The thread's index in the thread list (-1: not in it)
    s32 IndexOfThread(const JobThread* pThread) const;
    /// The thread active again, unpaired; its partner neither
    void Unpair(JobThreadState& state);
};
static_assert(NN_OFFSETOF(JobQueue, flags) == 0x08);
static_assert(NN_OFFSETOF(JobQueue, level) == 0x09);
static_assert(NN_OFFSETOF(JobQueue, nextThreshold) == 0x0a);
static_assert(NN_OFFSETOF(JobQueue, levels) == 0x10);
static_assert(NN_OFFSETOF(JobQueue, threads) == 0x20);
static_assert(NN_OFFSETOF(JobQueue, threadStates) == 0x30);
static_assert(NN_OFFSETOF(JobQueue, queued) == 0x50);
static_assert(NN_OFFSETOF(JobQueue, slots) == 0x68);
static_assert(NN_OFFSETOF(JobQueue, idleEvent) == 0x98);
static_assert(NN_OFFSETOF(JobQueue, pPicker) == 0xa8);
static_assert(NN_OFFSETOF(JobQueue, mutex) == 0xb0);

struct JobDoneResult;
struct JobDoneMessage;

/// A job's state (Job::state): 0 or Done settled, Settling settling, the others busy
enum class JobState : u8 {
    None = 0,
    Done = 1,
    Queued = 2,      // (also: about to run on a queue thread that submitted it)
    Taken = 3,       // taken off the queue by a thread
    Finishing = 4,
    Running = 5,     // run by the thread pThread (it is completed)
    Settling = 6,
};

/// Job::flags
enum class JobFlag : u8 {
    None = 0,
    Signals = 1u << 0,       // its event signalled once it has run
    Synchronous = 1u << 1,   // its submit waits for it
    Waited = 1u << 2,        // a waiter cleared its event
    Ran = 1u << 3,
    Paired = 1u << 4,        // its description's pairsThread: run with a partner thread
};
NN_UTIL_ENUM_FLAGS(JobFlag)

/// Job::runFlags (+0x0a)
enum class JobRunFlag : u8 {
    None = 0,
    OnMarkedThread = 1u << 0,   // while it runs on a thread of positive marksJobs (told to its group)
};
NN_UTIL_ENUM_FLAGS(JobRunFlag)

/// A job's base (0x88 bytes; the jobs the queue makes are larger); its virtual functions are the game's (the engine's
/// job, a pool's job classes)
struct GUEST_CLASS(vt_job, vt_job_pool, vt_res_handle_job) Job {
    const void* pVirtuals;
    u8 priority;                        // +0x08: its slot of the queue
    JobFlag flags;                      // +0x09
    JobRunFlag runFlags;                // +0x0a
    JobState state;                     // +0x0b
    u8 reserved0c[0x10 - 0x0c];
    JobGroup* pGroup;                   // +0x10: its description's
    u64 tag;                            // +0x18: given to its run listener
    JobQueue* pQueue;                   // +0x20: the queue that runs it
    JobThread* pThread;                 // +0x28: the thread that runs it
    JobDoneListener* pDoneListener;     // +0x30: told once that it ran (a JobDoneMessage)
    JobRunListener* pRunListener;       // +0x38: told once that it runs (a JobRunMessage)
    sead::ListNode queueNode;           // +0x40: in its queue's list (the queue's link offset)
    u8 reserved50[0x70 - 0x50];
    nn::os::LightEventType doneEvent;   // +0x70: signalled once it has run
    u8 reserved7c[0x80 - 0x7c];
    const char* pName;                  // +0x80

    /// Its state, read as other threads may write it (relaxed)
    JobState LoadState() const {
        return nn::os::AtomicRef<JobState>(const_cast<JobState&>(state)).load(nn::os::MemoryOrder_Relaxed);
    }

    /// The job as the class of the type object (a guarded static of the game's: the cast compares its address), that
    /// class or one derived from it, else null (+0x0; Job::CastTo, vt_job the jobs' root)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
    /// Told it was allocated (a unit's jobs, with a scratch buffer of the caller's; the engine's answers true)
    GUEST_VIRTUAL(0x20) bool Prepare(void* pScratch);
    /// Fills the job from the description
    GUEST_VIRTUAL(0x28) void Fill(const JobArg& arg);
    /// Its work: DoInvoke, with PoolJob::Run run inline when the table has it (as the engine's code does)
    void Invoke();
    /// Its work (the engine's code runs TellGroup inline when the table has it)
    GUEST_VIRTUAL_DEFAULT(0x30, job_tell_group, TellGroup) void DoInvoke();
    /// The work of a job that only tells its group: the group (when it has one) told its tag, priority and
    GUEST_REPLACE(job_tell_group) /// JobRunFlag::OnMarkedThread (job_tell_group)
    void TellGroup();
    /// After its work, under its queue's lock
    GUEST_VIRTUAL(0x38) void OnInvoked();
    /// Its settle's own part: DoFinish, with a pool's job's (PoolJob::SettleTicket) run inline when the table has it
    void Finish();
    /// Its settle's own part (the engine's empty one skipped when the table has it)
    GUEST_VIRTUAL_DEFAULT(0x40, job_finish_none, FinishNone) void DoFinish();
    /// The engine's job's: nothing (job_finish_none)
    void FinishNone() {}   // engine: empty (f_836ea180)
    /// Run by a waiter that took it off its queue still queued (WaitJob), after its run listener was told: the engine's
    /// job's does nothing; a pool's job's runs its +0x60, sets its ticket's state 3 and gives the job back to its pool
    GUEST_VIRTUAL(0x48) void RunQueued();
    GUEST_REPLACE(job_execute) /// Its work, then running (job_execute)
    void Execute();
    /// Its done listener told (once) that it ran; the listener may submit it again (the result's isResubmitted): it is
    GUEST_REPLACE(job_complete) /// not settled then (f_801bce70)
    void Complete(JobDoneResult& result);
    GUEST_REPLACE(job_settle) /// Finished and settled: its event signalled when it signals, then marked ran (f_836e9bf0)
    void Settle();
    GUEST_REPLACE(job_is_running_here) /// Run now by this thread (f_80b7e970)
    bool IsRunningHere() const;
};
static_assert(NN_OFFSETOF(Job, state) == 0x0b);
static_assert(NN_OFFSETOF(Job, pGroup) == 0x10);
static_assert(NN_OFFSETOF(Job, pQueue) == 0x20);
static_assert(NN_OFFSETOF(Job, pThread) == 0x28);
static_assert(NN_OFFSETOF(Job, pRunListener) == 0x38);
static_assert(NN_OFFSETOF(Job, queueNode) == 0x40);
static_assert(NN_OFFSETOF(Job, doneEvent) == 0x70);
static_assert(NN_OFFSETOF(Job, pName) == 0x80);
static_assert(sizeof(Job) == 0x88);

/// What a job's run listener is told (the engine's message class: virtual function 0 its cast, 1 its description)
struct JobRunMessage {
    /// (also what a job's group is told)
    struct Info {
        u64 tag;            // the job's
        u8 priority = 0;    // +0x08: the job's (its group's message)
        u8 isOnMarkedThread = 0;   // +0x09: the job's JobRunFlag::OnMarkedThread (its group's message)
    };

    const void* pVirtuals;
    Job* pJob;            // +0x08
    Info* pInfo;          // +0x10
};
static_assert(sizeof(JobRunMessage) == 0x18);

/// The class table of JobRunMessage
__attribute__((weak)) extern const u8 s_JobRunMessageVirtuals[];

/// What a job's done listener is told (the engine's message class)
struct JobDoneMessage {
    const void* pVirtuals;
    u8 isWaited;                    // +0x08: a waiter cleared its event (JobFlag::Waited)
    Job* pJob;                      // +0x10
    JobRunMessage::Info* pInfo;     // +0x18
};
static_assert(sizeof(JobDoneMessage) == 0x20);

/// What a job's done listener answers (the engine's class)
struct JobDoneResult {
    const void* pVirtuals;
    u8 isResubmitted = 0;   // +0x08: the listener submitted the job again: not settled
};
static_assert(sizeof(JobDoneResult) == 0x10);

/// The class tables of JobDoneMessage and JobDoneResult
__attribute__((weak)) extern const u8 s_JobDoneMessageVirtuals[];
__attribute__((weak)) extern const u8 s_JobDoneResultVirtuals[];
/// The class table of JobArg
__attribute__((weak)) extern const u8 s_JobArgVirtuals[];

/// Waits until the job has run: one still queued is run here, its queue signalled; one running is waited on (its
GUEST_REPLACE(job_wait) /// event) (f_80036920)
void WaitJob(Job& job);

/// An engine event (0x30; a job's +0x50 is one, its doneEvent its event): its light event at +0x20
struct JobEvent {
    u8 reserved00[0x20];
    nn::os::LightEventType event;   // +0x20
    u8 reserved2c[0x30 - 0x2c];

    GUEST_REPLACE(job_event_timed_wait) /// Waits for the event at most the ticks given; whether it was signalled (f_80d98ff0)
    bool TimedWait(nn::os::Tick ticks);
};
static_assert(NN_OFFSETOF(JobEvent, event) == 0x20);
static_assert(sizeof(JobEvent) == 0x30);

/// A job of a pool (made from a description): back on its pool once its ticket has settled
struct GUEST_CLASS(vt_job_pool, vt_res_handle_job) PoolJob : Job {
    JobPool* pPool;        // +0x88
    JobTicket* pTicket;    // +0x90: the ticket it is tied to, while it is

    GUEST_REPLACE(job_release) /// Unties the job from its ticket under its queue's lock; a settled ticket's job goes back on its pool (f_8002f420)
    void Release();
    /// Its finish (virtual +0x40): its ticket settled done (none: the job back on its pool), then the ticket released
    GUEST_REPLACE(job_settle_ticket) /// when it has a queue (job_settle_ticket)
    void SettleTicket();
    GUEST_REPLACE(job_pool_run) /// Its work (virtual +0x30): its group told (TellGroup), then its own part (OnRun) (job_pool_run)
    void Run();
    /// Its own part of the work: DoOnRun, with res::HandleJob::ReleaseHandle run inline when the table has it (as the
    /// engine's code does)
    void OnRun();
    /// Its own part of the work (the engine's empty one skipped when the table has it)
    GUEST_VIRTUAL_DEFAULT(0x50, job_on_run_none, OnRunNone) void DoOnRun();
    /// The engine's empty one (job_on_run_none)
    void OnRunNone() {}   // engine: empty (f_83bb4540)
    /// Whether the job's work is a pool job's, Run (a class test, as the engine's code makes it on any job)
    GUEST_VIRTUAL_IS(0x30, job_pool_run) bool RunsPool() const;
    /// Whether the job's settle's own part is a pool job's, SettleTicket (the same)
    GUEST_VIRTUAL_IS(0x40, job_settle_ticket) bool SettlesTicket() const;
};
static_assert(NN_OFFSETOF(PoolJob, pPool) == 0x88);
static_assert(NN_OFFSETOF(PoolJob, pTicket) == 0x90);

/// The jobs made from descriptions (the resource manager's +0x190): taken from the list of its side, given back on
/// the other's
struct JobPool {
    u8 reserved00;
    u8 side;                                  // +0x01: the list the jobs are taken from
    u8 reserved02[0x10 - 0x02];
    nn::os::MutexType takeMutex;              // +0x10
    nn::os::MutexType returnMutex;            // +0x30
    u8 reserved50[0x70 - 0x50];
    nn::os::LightEventType returnedEvent;     // +0x70: a job given back
    u8 reserved7c[0x80 - 0x7c];
    JobEvent takeEvent;                       // +0x80: waited on 1 ms at a time while none of the side's jobs has run
    sead::OffsetList<PoolJob> lists[2];       // +0xb0
    s32 jobCount;                             // +0xe0: its jobs (none: the submit makes none)

    /// The list of the side (one past both: the first)
    sead::OffsetList<PoolJob>& List(u8 listSide) { return lists[listSide < 2 ? listSide : 0]; }
    /// Takes a job that has run off the list jobs are taken from; when that is empty the sides flip until one has
    /// jobs, waiting for a job given back (inlined in f_801b5590)
    PoolJob* Take();
    GUEST_REPLACE(job_pool_return) /// Gives the job back: on the list of the other side, the event signalled (f_801b6120; inlined in f_8002f420)
    void Return(PoolJob& job);
};
static_assert(NN_OFFSETOF(JobPool, side) == 0x01);
static_assert(NN_OFFSETOF(JobPool, returnMutex) == 0x30);
static_assert(NN_OFFSETOF(JobPool, returnedEvent) == 0x70);
static_assert(NN_OFFSETOF(JobPool, takeEvent) == 0x80);
static_assert(NN_OFFSETOF(JobPool, lists) == 0xb0);
static_assert(NN_OFFSETOF(JobPool, jobCount) == 0xe0);

/// A wait for a pool's job (a handle's +0x10): the submit ties them (state pending, one waiter); the last waiter lets
/// the job go
/// A ticket's state (JobTicket::state)
enum class JobTicketState : s32 {
    None = 0,
    Pending = 1,
    Done = 2,
    Failed = 3,
};

struct JobTicket {
    JobTicketState state;
    s32 waiters;           // +0x04
    PoolJob* pJob;         // +0x08: the job, while there is one
    JobQueue* pQueue;      // +0x10: its queue

    /// Its state, read as other threads may write it (relaxed)
    JobTicketState LoadState() const {
        return nn::os::AtomicRef<JobTicketState>(const_cast<JobTicketState&>(state)).load(nn::os::MemoryOrder_Relaxed);
    }

    GUEST_REPLACE(resource_ticket_wait) /// Waits until the job has run (running the queue's jobs meanwhile), then lets it go as Release does (f_8071e280)
    void Wait();
    GUEST_REPLACE(resource_ticket_wait_done) /// Waits until the job has signalled that it ran, then lets it go as Release does (f_801b27a0)
    bool WaitDone();
    GUEST_REPLACE(resource_ticket_release) /// Under the queue's lock, one waiter less; the last lets the job go (f_80d99030)
    void Release();
};
static_assert(NN_OFFSETOF(JobTicket, pJob) == 0x08);
static_assert(NN_OFFSETOF(JobTicket, pQueue) == 0x10);
static_assert(sizeof(JobTicket) == 0x18);

/// What the queue makes a job from (the engine's job description classes; the queue copies it)
struct JobArg {
    const void* pVirtuals = nullptr;
    u8 signals = 1;               // +0x08: its job signals its event once it has run (as a waited one does)
    u8 isWaited = 1;              // +0x09: the submit returns once the job has run
    u8 pairsThread = 0;           // +0x0a: the job's flag JobFlag::Paired
    u8 priority = 0;              // +0x0b
    u8 reserved0c[4] = {};
    JobThread* pThread = nullptr;    // +0x10: the thread whose queue runs it, when pQueue is null
    JobQueue* pQueue = nullptr;      // +0x18: (the submit sets it from pThread)
    JobGroup* pGroup = nullptr;      // +0x20: the job's
    u64 tag = 0;                     // +0x28: the job's
    JobRunListener* pRunListener = nullptr;     // +0x30: the job's
    JobDoneListener* pDoneListener = nullptr;   // +0x38: the job's
    const char* pName = nullptr;     // +0x40
};
static_assert(NN_OFFSETOF(JobArg, priority) == 0x0b);
static_assert(NN_OFFSETOF(JobArg, pThread) == 0x10);
static_assert(NN_OFFSETOF(JobArg, pGroup) == 0x20);
static_assert(NN_OFFSETOF(JobArg, tag) == 0x28);
static_assert(NN_OFFSETOF(JobArg, pName) == 0x40);
static_assert(sizeof(JobArg) == 0x48);

/// A job to run: its description and the ticket that waits for it
struct JobSubmit {
    Job* pJob = nullptr;                // a job to fill, else one the pool gives (and the submit clears again)
    JobArg* pArg = nullptr;             // +0x08
    JobTicket* pTicket = nullptr;       // +0x10: a ticket the job is tied to
};
static_assert(sizeof(JobSubmit) == 0x18);

/// What a job tells (its group: the engine's delegates of the message, bool (JobRunMessage::Info&)); its virtual
/// function is the game's (the function delegate's, the member function delegates', the resource manager's load group)
struct GUEST_CLASS(vt_job_function_group, vt_job_member_group, vt_job_member_delegate) JobGroup {
    const void* pVirtuals;

    /// Told the message: its answer
    GUEST_VIRTUAL(0x0) bool Tell(JobRunMessage::Info& info);
};

/// What a job's run listener is (the engine's function delegate of the message); its virtual function is the game's
struct GUEST_CLASS(vt_job_run_function) JobRunListener {
    const void* pVirtuals;

    /// Told that the job runs
    GUEST_VIRTUAL(0x0) void Tell(JobRunMessage& message);
};

/// What a job's done listener is (the resource manager's: its units' load jobs'); its virtual function is the game's
struct GUEST_CLASS(vt_res_unit_done_listener) JobDoneListener {
    const void* pVirtuals;

    /// Told that the job ran: the result's isResubmitted set when it submitted the job again
    GUEST_VIRTUAL(0x0) void Tell(JobDoneResult& result, JobDoneMessage& message);
};

/// A job group that calls a function with the group's message (the engine's function delegate)
struct GUEST_CLASS(vt_job_function_group) JobFunctionGroup : JobGroup {
    /// Whether a group is of this class (a class test, as the engine's code makes it on any group)
    GUEST_VIRTUAL_IS(0x0, job_function_group_tell) bool IsFunctionGroup() const;

    GuestCode function;   // +0x08: called with the message (bool (JobRunMessage::Info*)); 0: none

    GUEST_REPLACE(job_function_group_tell) /// Its function called with the message; false without one (its virtual function 0, job_function_group_tell)
    bool Tell(JobRunMessage::Info& info);
};
static_assert(sizeof(JobFunctionGroup) == 0x10);

/// A job group that calls a member function of an object (the engine's member function delegate)
struct GUEST_CLASS(vt_job_member_group) JobMemberGroup : JobGroup {
    /// Whether a group is of this class (a class test, as the engine's code makes it on any group)
    GUEST_VIRTUAL_IS(0x0, job_member_group_tell) bool IsMemberGroup() const;

    void* pObject;                  // +0x08: null: none
    sead::MemberFunction method;    // +0x10: the member function called on it

    /// The member function called on the adjusted object with the message; false without object or function (its
    GUEST_REPLACE(job_member_group_tell) /// virtual function 0, job_member_group_tell)
    bool Tell(JobRunMessage::Info& info);
};
static_assert(sizeof(JobMemberGroup) == 0x20);

/// The resource manager's member groups (their function resource_load_group_tell: the member group's, the manager's
/// members inlined)
struct GUEST_CLASS(vt_res_load_group) ResourceLoadGroup : JobMemberGroup {
    /// Whether a group is of this class (a class test, as the engine's code makes it on any group)
    GUEST_VIRTUAL_IS(0x0, resource_load_group_tell) bool IsResourceLoadGroup() const;

    /// The member group's Tell (the game's has the manager's load and "ClearCaches" members inlined; libs' runs them as
    GUEST_REPLACE(resource_load_group_tell) /// the members they are)
    bool Tell(JobRunMessage::Info& info);
};

/// Fills the job (or one taken from the pool) from its description, ties it to the ticket and queues it; a waited
/// one has run on return (run here when this thread is one of its queue's). A job that cannot be queued goes back on
GUEST_REPLACE(job_queue_submit) /// the pool when the pool gave it (f_801b5590)
void SubmitJob(JobPool* pPool, JobSubmit& submit);
/// Fills the job from the description and queues it (or runs it here, a waited job of this queue thread); false when
GUEST_REPLACE(job_queue_from_arg) /// it has neither a thread nor a queue, or cannot be queued: busy elsewhere, or in a list already (f_801bca90)
bool QueueJob(Job& job, JobArg& arg);
/// Runs the job on the queue thread (a waited job submitted on it): run, completed and settled under the thread's
/// queue's lock as the thread's loop does (job_run_on_thread)
GUEST_REPLACE(job_run_on_thread) void RunJobOnThread(Job& job, JobThread& thread);

// ---- engine calls ----

/// The job as a pool's job (its class check, Job::CastTo, against the class's description, made at its first use as
/// the engine's guarded static), or null
PoolJob* CastPoolJob(Job* pJob);
/// Tells the job's group its message (JobGroup::Tell; the engine's code runs the delegates' Tell inline and calls the
/// units' load group's directly, which is the member group's with the manager's members inlined)
void TellJobGroup(JobGroup& group, JobRunMessage::Info& info);
/// The function of a JobFunctionGroup called with the message (the engine's code runs the count ring's drain inline
/// and calls the other functions it knows directly; libs runs its ports of those, RunGroupFunction the rest)
bool CallJobGroupFunction(GuestCode function, JobRunMessage::Info& info);
/// The member function of a JobMemberGroup called on the object with the message (libs runs its ports of the
/// resource manager's, RunGroupMember the rest)
bool CallJobGroupMember(GuestCode function, void* pObject, JobRunMessage::Info& info);
/// A JobFunctionGroup's function libs has no port of, called with the message
GUEST_CODE(resource_unit_load_of_tag) bool RunGroupFunction(GuestCode function, JobRunMessage::Info& info);
/// A JobMemberGroup's member function libs has no port of, called on the object with the message (the units'
/// release run's among them)
GUEST_CODE(resource_general_format_async_run) bool RunGroupMember(GuestCode function, void* pObject, JobRunMessage::Info& info);

}  // namespace engine
