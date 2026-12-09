#pragma once

#include <cstddef>

#include "nn/os/os_LightEvent.h"
#include "nn/types.h"

// The engine's job queue: jobs made from a description and run by the queue's threads (work/handover/asset-loading.md,
// "Job queue")

namespace engine {

/// A queue of jobs and the threads that run them (not ported)
struct JobQueue;

/// A job's base (0x88 bytes; the jobs the queue makes are larger)
struct Job {
    static constexpr u8 State_Done = 1;       // state: 0 or 1 settled, State_Settling settling, the others busy
    static constexpr u8 State_Settling = 6;

    const void* pVirtuals;
    u8 unk08[3];
    u8 state;                           // +0x0b
    u8 unk0c[0x70 - 0x0c];
    nn::os::LightEventType doneEvent;   // +0x70: signalled once it has run
    u8 unk7c[0x88 - 0x7c];
};
static_assert(offsetof(Job, state) == 0x0b);
static_assert(offsetof(Job, doneEvent) == 0x70);
static_assert(sizeof(Job) == 0x88);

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
    void* pTicket = nullptr;            // +0x10: a ticket the job is tied to
};
static_assert(sizeof(JobSubmit) == 0x18);

// ---- engine calls (not ported: the job queue) ----

/// Makes (or fills) the job from its description and queues it; a waited one has run on return (f_801b5590)
void SubmitJob(JobQueue* pQueue, JobSubmit& submit);
/// Waits until the job has run, running the queue's jobs meanwhile (f_80036920)
void WaitJob(Job& job);

}  // namespace engine
