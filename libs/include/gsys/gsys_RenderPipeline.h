#pragma once

#include "gsys/gsys_Env.h"
#include "gsys/gsys_JobRecord.h"
#include "nn/types.h"

// The render pipeline (the engine's layer L: [manager+0x38][i], render_pass_desc_init's x0): its queue sets (one per
// view, each with the six pass queues), its pass switches and its job list, the render jobs the schedulers run.
// Every offset in a comment is the engine's; unknown spans are reservedXXXX arrays. Grown with the ports that move
// here (the job cut and claim so far).

namespace gsys {

/// A pass queue of a queue set (0x100 bytes; the records a pass draws, render_job_record's x0)
struct RenderQueue {
    u8 reserved00[8] = {};
    u8 flags = 0;                                 // +0x08
    u8 itemBit = 0;                               // +0x09
    u8 reserved0a[2] = {};
    s32 sortMode = 0;                             // +0x0c
    u32 requiredMask = 0;                         // +0x10: jobs only for a key whose item mask is inside it
    u32 presentMask = 0;                          // +0x14: the records' masks, or'ed
    u32 itemBits = 0;                             // +0x18
    u32 registeredMask = 0;                       // +0x1c: the registered keys' item masks
    const JobQueueRecord** ppRecords = nullptr;   // +0x20
    s32 capacity = 0;                             // +0x28
    s32 recordCount = 0;                          // +0x2c
    u8 reserved30[0x100 - 0x30] = {};
};
static_assert(NN_OFFSETOF(RenderQueue, flags) == 0x08);
static_assert(NN_OFFSETOF(RenderQueue, requiredMask) == 0x10);
static_assert(NN_OFFSETOF(RenderQueue, registeredMask) == 0x1c);
static_assert(NN_OFFSETOF(RenderQueue, ppRecords) == 0x20);
static_assert(NN_OFFSETOF(RenderQueue, recordCount) == 0x2c);
static_assert(sizeof(RenderQueue) == 0x100);

constexpr s32 RenderQueueCount = 6;

/// A view's queue set (0x830 bytes)
struct RenderQueueSet {
    u16 viewBlockIndex = 0;                       // +0x000: the model's view block index
    u8 reserved002[0x1d8 - 0x002] = {};
    RenderQueue queues[RenderQueueCount];         // +0x1d8
    u8 reserved7d8[0x830 - 0x7d8] = {};           // +0x7d8: the material groups, +0x810 flags
};
static_assert(NN_OFFSETOF(RenderQueueSet, queues) == 0x1d8);
static_assert(sizeof(RenderQueueSet) == 0x830);

/// One render job: a range of a queue's records drawn for a pass by its key (0x28 bytes)
struct RenderJobEntry {
    const void* pPass = nullptr;                  // +0x00: the pass (a view element or a probe set's pass)
    RenderQueue* pQueue = nullptr;                // +0x08
    const CascadePassKey* pKey = nullptr;         // +0x10
    JobQueueRange range;                          // +0x18
    u32 hint = 0;                                 // +0x20: the cost hint (ShadowJobHintMode); read only by the
                                                  // schedulers' sort of the pointer list
    u32 reserved24 = 0;
};
static_assert(NN_OFFSETOF(RenderJobEntry, range) == 0x18);
static_assert(NN_OFFSETOF(RenderJobEntry, hint) == 0x20);
static_assert(sizeof(RenderJobEntry) == 0x28);

/// The pipeline L
struct RenderPipeline {
    static constexpr u8 PassEnable_Register = 1u << 0;
    static constexpr u8 PassEnable_Jobs = 1u << 1;
    static constexpr u8 JobFlags3b15_Jobs = 1u << 6;   // render_pass_desc_init's extra gate
    static constexpr u8 JobFlags3b19_Jobs = 1u << 1;

    u8 reserved0000[0x140] = {};
    u8 passEnable[ShadowPassEntryCount] = {};     // +0x140: PassEnable_*
    u8 reserved0163[0x3278 - 0x163] = {};
    u32 queueSetCount = 0;                        // +0x3278: a set index at or past it uses set 0
    u8 reserved327c[4] = {};
    RenderQueueSet* pQueueSets = nullptr;         // +0x3280
    u8 reserved3288[0x3b15 - 0x3288] = {};
    u8 jobFlags3b15 = 0;                          // +0x3b15
    u8 reserved3b16[3] = {};
    u8 jobFlags3b19 = 0;                          // +0x3b19
    u8 reserved3b1a[0x3c08 - 0x3b1a] = {};
    u64 jobList = 0;                              // +0x3c08: != 0: jobs on (render_job_record's x2)
    u32 entryLimit = 0;                           // +0x3c10: an entry index at or past it uses entry 0
    u8 reserved3c14[4] = {};
    RenderJobEntry* pEntries = nullptr;           // +0x3c18
    u32 entryCounter = 0;                         // +0x3c20 (zeroed each frame)
    u8 reserved3c24[4] = {};
    s32 jobCount = 0;                             // +0x3c28 (zeroed each frame): the jobs the schedulers run
    s32 pointerLimit = 0;                         // +0x3c2c
    RenderJobEntry** ppPointers = nullptr;        // +0x3c30: the entries, for the schedulers' sort by hint
    u32 recordsPerJob = 0;                        // +0x3c38
    s32 maxJobs = 0;                              // +0x3c3c
    u8 reserved3c40[0x3c84 - 0x3c40] = {};
    s32 runCounter = 0;                           // +0x3c84 (zeroed each frame): the schedulers' claims

    /// A pass's queue cut into render jobs (with jobs on, the key's item mask inside the queue's required mask):
    /// recordCount / recordsPerJob jobs, at most maxJobs, each an equal share of the records, the last also the
    /// remainder; each gets an entry, its cost hint by the key's job hint mode, and a pointer.
    void CutQueueJobs(const void* pPass, RenderQueue* pQueue, const CascadePassKey* pKey);
    /// The schedulers' claim: the next job to run (render_job_record), or null when all are claimed.
    const RenderJobEntry* NextJob();
};
static_assert(NN_OFFSETOF(RenderPipeline, passEnable) == 0x140);
static_assert(NN_OFFSETOF(RenderPipeline, queueSetCount) == 0x3278);
static_assert(NN_OFFSETOF(RenderPipeline, pQueueSets) == 0x3280);
static_assert(NN_OFFSETOF(RenderPipeline, jobFlags3b15) == 0x3b15);
static_assert(NN_OFFSETOF(RenderPipeline, jobFlags3b19) == 0x3b19);
static_assert(NN_OFFSETOF(RenderPipeline, jobList) == 0x3c08);
static_assert(NN_OFFSETOF(RenderPipeline, entryLimit) == 0x3c10);
static_assert(NN_OFFSETOF(RenderPipeline, pEntries) == 0x3c18);
static_assert(NN_OFFSETOF(RenderPipeline, entryCounter) == 0x3c20);
static_assert(NN_OFFSETOF(RenderPipeline, jobCount) == 0x3c28);
static_assert(NN_OFFSETOF(RenderPipeline, pointerLimit) == 0x3c2c);
static_assert(NN_OFFSETOF(RenderPipeline, ppPointers) == 0x3c30);
static_assert(NN_OFFSETOF(RenderPipeline, recordsPerJob) == 0x3c38);
static_assert(NN_OFFSETOF(RenderPipeline, maxJobs) == 0x3c3c);
static_assert(NN_OFFSETOF(RenderPipeline, runCounter) == 0x3c84);

}  // namespace gsys
