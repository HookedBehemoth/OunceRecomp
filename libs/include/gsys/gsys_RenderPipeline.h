#pragma once

#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_JobRecord.h"
#include "nn/os/os_Thread.h"
#include "nn/types.h"

// The render pipeline (the engine's layer L: [manager+0x38][i], render_pass_desc_init's x0): its queue sets (one per
// view, each with the six pass queues), its pass switches and its job list, the render jobs the schedulers run.
// Every offset in a comment is the engine's; unknown spans are reservedXXXX arrays. Grown with the ports that move
// here: the draw queue build (the schedulers' first job: the queues' sort keys, masks and order, the views' material
// groups) and the job cut and claim.

namespace gsys {

/// A pass queue of a queue set (0x100 bytes; the records a pass draws, render_job_record's x0)
struct RenderQueue {
    static constexpr u8 Flag_HasKeyTop10 = 1u << 0;   // a record's sort key has top bits 10 (written by the build)
    static constexpr u8 Flag_HasKeyTop00 = 1u << 1;   // a record's sort key has top bits 00 (written by the build)
    static constexpr u8 Flag_KeyBit45 = 1u << 5;      // the sort keys take bit 45 (RecordState_KeyBit45, item bit)

    /// sortMode: 0 .. 4 sort the records by key (all the same heap sort); others leave them
    static constexpr s32 SortMode_Last = 4;

    u8 reserved00[8] = {};
    u8 flags = 0;                                 // +0x08: Flag_*
    u8 itemBit = 0;                               // +0x09: the ShapeListItem::unk28 bit that keeps bit 45 off
    u8 reserved0a[2] = {};
    s32 sortMode = 0;                             // +0x0c: from the pipeline's sortModes
    u32 requiredMask = 0;                         // +0x10: jobs only for a key whose item mask is inside it
    u32 presentMask = 0;                          // +0x14: the records' masks, or'ed
    u32 itemBits = 0;                             // +0x18: the records' items' unk10, or'ed
    u32 registeredMask = 0;                       // +0x1c: the registered keys' item masks
    ShapeListRecord** ppRecords = nullptr;        // +0x20
    s32 capacity = 0;                             // +0x28
    s32 recordCount = 0;                          // +0x2c
    u8 reserved30[0x100 - 0x30] = {};

    /// The queue's finish once its records are in: each record's sort key (bits 44..47 cleared, bit 45 by
    /// Flag_KeyBit45), the flags' key classes, the masks, then the records' sort by key
    void Finish();
};
static_assert(NN_OFFSETOF(RenderQueue, flags) == 0x08);
static_assert(NN_OFFSETOF(RenderQueue, requiredMask) == 0x10);
static_assert(NN_OFFSETOF(RenderQueue, registeredMask) == 0x1c);
static_assert(NN_OFFSETOF(RenderQueue, ppRecords) == 0x20);
static_assert(NN_OFFSETOF(RenderQueue, recordCount) == 0x2c);
static_assert(sizeof(RenderQueue) == 0x100);

constexpr s32 RenderQueueCount = 6;

/// A material group of a view: the records of one material group id (8 bytes)
struct MaterialGroup {
    f32 depth = 0.0f;   // +0x0: the largest view distance (the model view's unk60 + the sphere's radius)
    u16 minKey = 0;     // +0x4: the smallest sort key >> 48
    u16 index = 0;      // +0x6: the group's index (the records' subIndex)
};
static_assert(sizeof(MaterialGroup) == 8);

/// A view's material groups over two of its queues (0x38 bytes)
struct MaterialGroupList {
    u8 reserved00[8] = {};
    RenderQueue* pFirst = nullptr;                // +0x08
    RenderQueue* pSecond = nullptr;               // +0x10
    s32 count = 0;                                // +0x18
    s32 capacity = 0;                             // +0x1c: of ppList
    MaterialGroup** ppList = nullptr;             // +0x20: the groups, sorted by depth then minKey
    u32 entryLimit = 0;                           // +0x28: an index at or past it uses entry 0
    u8 reserved2c[4] = {};
    MaterialGroup* pEntries = nullptr;            // +0x30

    /// The groups of the two queues' records (each record's subIndex its group's index, in first-seen order; the
    /// group's depth the largest, minKey the smallest over its records), then the list's sort
    void Build(u16 viewBlockIndex);
};
static_assert(NN_OFFSETOF(MaterialGroupList, pFirst) == 0x08);
static_assert(NN_OFFSETOF(MaterialGroupList, count) == 0x18);
static_assert(NN_OFFSETOF(MaterialGroupList, ppList) == 0x20);
static_assert(NN_OFFSETOF(MaterialGroupList, entryLimit) == 0x28);
static_assert(NN_OFFSETOF(MaterialGroupList, pEntries) == 0x30);
static_assert(sizeof(MaterialGroupList) == 0x38);

/// A view's queue set (0x830 bytes)
struct RenderQueueSet {
    static constexpr u8 Flag_PassConfig13 = 1u << 1;   // the pass config's flags bit 13

    u16 viewBlockIndex = 0;                       // +0x000: the model's view block index
    u8 reserved002[0x1d8 - 0x002] = {};
    RenderQueue queues[RenderQueueCount];         // +0x1d8
    MaterialGroupList materialGroups;             // +0x7d8
    u8 flags = 0;                                 // +0x810: Flag_*
    u8 reserved811[0x830 - 0x811] = {};
};
static_assert(NN_OFFSETOF(RenderQueueSet, queues) == 0x1d8);
static_assert(NN_OFFSETOF(RenderQueueSet, materialGroups) == 0x7d8);
static_assert(NN_OFFSETOF(RenderQueueSet, flags) == 0x810);
static_assert(sizeof(RenderQueueSet) == 0x830);

/// The pass config (the fields the draw queue build reads)
struct RenderPassConfig {
    static constexpr u32 Flag_QueueSet13 = 1u << 13;   // into RenderQueueSet::Flag_PassConfig13

    u8 reserved00[0x18] = {};
    u32 flags = 0;                                // +0x18
};
static_assert(NN_OFFSETOF(RenderPassConfig, flags) == 0x18);

/// The argument of the pipeline's views update
struct RenderViewUpdateArg {
    u32 coreIndex = 0;
    u32 unk04 = 0;
    u8 unk08 = 0;
};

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
    static constexpr u32 Flag3200_GatherPending = 1u << 12;   // cleared once the queue sets are gathered

    u8 reserved0000[0x140] = {};
    u8 passEnable[ShadowPassEntryCount] = {};     // +0x140: PassEnable_*
    u8 reserved0163[0x1b70 - 0x163] = {};
    const RenderPassConfig* pPassConfig = nullptr;   // +0x1b70
    u8 reserved1b78[0x3200 - 0x1b78] = {};
    u32 flags3200 = 0;                            // +0x3200: Flag3200_*
    u8 reserved3204[0x3270 - 0x3204] = {};
    const RenderPipeline* pConfigPipeline = nullptr;   // +0x3270: whose pass config the queue sets take
    u32 queueSetCount = 0;                        // +0x3278: a set index at or past it uses set 0
    u8 reserved327c[4] = {};
    RenderQueueSet* pQueueSets = nullptr;         // +0x3280
    u8 reserved3288[0x32a2 - 0x3288] = {};
    u8 gatherCount = 0;                           // +0x32a2: the queue sets the build gathers
    u8 reserved32a3[3] = {};
    u8 sortModes[RenderQueueCount] = {};          // +0x32a6: RenderQueue::sortMode by queue
    u8 reserved32ac[4] = {};
    s32 listCount = 0;                            // +0x32b0 (zeroed each frame): the queues listed
    s32 listCapacity = 0;                         // +0x32b4
    RenderQueue** ppList = nullptr;               // +0x32b8: the non-empty queues, by record count, largest first
    u8 reserved32c0[0x32e0 - 0x32c0] = {};
    s32 gatherClaims = 0;                         // +0x32e0 (zeroed each frame)
    s32 gathersDone = 0;                          // +0x32e4 (zeroed each frame)
    s32 finishClaims = 0;                         // +0x32e8 (zeroed each frame)
    s32 finishesDone = 0;                         // +0x32ec (zeroed each frame)
    u8 reserved32f0[0x3b15 - 0x32f0] = {};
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

    /// The pipeline's queue setup (not ported; the build's first phase)
    void SetupQueues();
    /// The views' update (not ported; after each pass of the build)
    void UpdateViews(const RenderViewUpdateArg& arg);
    /// The gather of the queue set claimed as `claim`: its material groups, its flags, and each non-empty queue's
    /// sort mode and place in the list
    void GatherQueueSet(s32 claim);
    /// The list's sort by record count, largest first
    void SortQueueList();

    /// A pass's queue cut into render jobs (with jobs on, the key's item mask inside the queue's required mask):
    /// recordCount / recordsPerJob jobs, at most maxJobs, each an equal share of the records, the last also the
    /// remainder; each gets an entry, its cost hint by the key's job hint mode, and a pointer.
    void CutQueueJobs(const void* pPass, RenderQueue* pQueue, const CascadePassKey* pKey);
    /// The schedulers' claim: the next job to run (render_job_record), or null when all are claimed.
    const RenderJobEntry* NextJob();
};
static_assert(NN_OFFSETOF(RenderPipeline, passEnable) == 0x140);
static_assert(NN_OFFSETOF(RenderPipeline, pPassConfig) == 0x1b70);
static_assert(NN_OFFSETOF(RenderPipeline, flags3200) == 0x3200);
static_assert(NN_OFFSETOF(RenderPipeline, pConfigPipeline) == 0x3270);
static_assert(NN_OFFSETOF(RenderPipeline, queueSetCount) == 0x3278);
static_assert(NN_OFFSETOF(RenderPipeline, gatherCount) == 0x32a2);
static_assert(NN_OFFSETOF(RenderPipeline, sortModes) == 0x32a6);
static_assert(NN_OFFSETOF(RenderPipeline, listCount) == 0x32b0);
static_assert(NN_OFFSETOF(RenderPipeline, ppList) == 0x32b8);
static_assert(NN_OFFSETOF(RenderPipeline, gatherClaims) == 0x32e0);
static_assert(NN_OFFSETOF(RenderPipeline, finishesDone) == 0x32ec);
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

/// The render pipelines' manager: the draw queue build every scheduler thread runs first, claiming work with the
/// pipelines' counters (0x220 bytes)
struct RenderPipelineManager {
    u8 reserved000[0x30] = {};
    s32 pipelineCount = 0;                        // +0x30
    u8 reserved034[4] = {};
    RenderPipeline* const* ppPipelines = nullptr; // +0x38
    u8 reserved040[0x20c - 0x40] = {};
    u32 setupStarted = 0;                         // +0x20c: bit i: pipeline i's setup claimed
    u32 setupDone = 0;                            // +0x210: bit i: pipeline i's setup done
    u8 reserved214[4] = {};
    u32 gatherDone = 0;                           // +0x218: bit i: pipeline i's queue sets gathered
    u8 reserved21c[4] = {};

    /// One thread's run of the build: each unclaimed pipeline's setup; the queue sets it claims (the thread that
    /// completes a pipeline's sorts its list); then, until every pipeline is set up and gathered, the listed queues
    /// it claims finished and every pipeline's views updated. coreSlot: the core index's TLS slot.
    void BuildDrawQueues(nn::os::TlsSlot coreSlot);

    /// The wait between the build's passes (not ported: the engine sleeps a fraction of a frame)
    static void WaitForPipelines();
};
static_assert(NN_OFFSETOF(RenderPipelineManager, pipelineCount) == 0x30);
static_assert(NN_OFFSETOF(RenderPipelineManager, ppPipelines) == 0x38);
static_assert(NN_OFFSETOF(RenderPipelineManager, setupStarted) == 0x20c);
static_assert(NN_OFFSETOF(RenderPipelineManager, setupDone) == 0x210);
static_assert(NN_OFFSETOF(RenderPipelineManager, gatherDone) == 0x218);
static_assert(sizeof(RenderPipelineManager) == 0x220);

/// The records' sort, ascending by the unsigned sort key (fewer than 2: nothing)
void SortRecordsByKey(ShapeListRecord** ppRecords, s32 count);

}  // namespace gsys
