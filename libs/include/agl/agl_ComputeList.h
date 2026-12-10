#pragma once

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Boundary.h"
#include "agl/agl_LayerList.h"

namespace agl {

/// The graphics system's lists for compute work beside the frame's drawing (RenderManager::jobs)
struct GpuJobs {
    static constexpr u32 KindCount = 6;

    static constexpr u16 Flag_AsyncCompute = 1u << 0;      // else the work goes into the parent's list
    static constexpr u16 Flag_RestoreOverlap = 1u << 2;
    static constexpr u16 Flag_AlwaysSetOverlap = 1u << 3;
    static constexpr u16 Flag_HeadSignalEvent = 1u << 4;
    static constexpr u16 Flag_HeadWaitEvent = 1u << 5;
    static constexpr u16 Flag_HeadInitPools = 1u << 6;
    static constexpr u16 Flag_HeadInitScratch = 1u << 7;
    static constexpr u16 Flag_HeadAny = Flag_HeadWaitEvent | Flag_HeadInitPools | Flag_HeadInitScratch;
    static constexpr u16 OverlapFlag_Off = 1u << 5;        // (wins over _On)
    static constexpr u16 OverlapFlag_On = 1u << 6;

    static constexpr u16 SubmitFlag_NoFence = 1u << 9;     // (of overlapFlags)
    static constexpr u16 SubmitFlag_WaitFence = 1u << 13;  // the CPU waits for the fence at once
    static constexpr u32 BankCount = 2;

    /// The lists that wait for the frame's submit
    struct WaitingLists {
        s32 count = 0;
        s32 capacity = 0;
        lyr::LayerList** ppLists = nullptr;
    };
    static_assert(sizeof(WaitingLists) == 0x10);

    struct TimestampReport {
        u64 gpuAddress = 0;            // +0x00
        u64 offset = 0;                // +0x08
        u64 unk10 = 0;                 // +0x10
        void* pPool = nullptr;         // +0x18
        const u8* const* ppMemory = nullptr;   // +0x20
    };
    static_assert(sizeof(TimestampReport) == 0x28);

    struct TimestampRing {
        u8 reserved00[8] = {};
        u32 count = 0;                 // +0x08
        u8 reserved0c[4] = {};
        TimestampReport* pReports = nullptr;   // +0x10
        u32 next = 0;                  // +0x18
    };
    static_assert(NN_OFFSETOF(TimestampRing, pReports) == 0x10);
    static_assert(NN_OFFSETOF(TimestampRing, next) == 0x18);

    struct Kind {
        static constexpr u16 Flag_FenceOption = 1u << 1;
        static constexpr u16 Flag_HeadPools = 1u << 2;
        static constexpr u16 Flag_HeadScratch = 1u << 3;
        static constexpr u16 Flag_HeadTimestamps = 1u << 4;
        static constexpr u16 Flag_Submits = 1u << 10;
        static constexpr u16 Flag_Fences = 1u << 11;
        static constexpr u16 Flag_ComputeHighPriority = 1u << 13;

        void* pQueue = nullptr;                  // +0x00: the NVN queue
        nn::os::MutexType* pMutex = nullptr;     // +0x08
        WaitingLists waiting[BankCount];         // +0x10
        u8 unk30[0x58 - 0x30] = {};
        u16 flags = 0;                           // +0x58: Flag_*
        u8 unk5a[2] = {};

        bool CanSubmit() const { return pQueue != nullptr && (flags & Flag_Submits) != 0; }
        void Submit(s32 handleCount, const u64* pHandles, bool flushes, bool finishes) const;
        s32 listCount = 0;   // +0x5c
    };
    static_assert(sizeof(Kind) == 0x60);

    u8 unk000[8] = {};
    Kind kinds[KindCount];                       // +0x008
    u16 flags = 0;                               // +0x248: Flag_*
    u16 overlapFlags = 0;                        // +0x24a: OverlapFlag_*
    u8 unk24c[4] = {};
    lyr::ListRecorder* pRecorder = nullptr;      // +0x250
    u8 unk258[8] = {};
    TimestampRing* pTimestampRing = nullptr;     // +0x260
    u64 lastTimestamp = 0;                       // +0x268
    TimestampReport* pCurrentReport = nullptr;   // +0x270
    TimestampReport* pLastReport = nullptr;      // +0x278
    u8 recordBank = 0;                           // +0x280: of the waiting lists
    u8 submitBank = 0;                           // +0x281
    u8 unk282[6] = {};
    nn::os::MutexType submitMutex;               // +0x288
    u8 unk2a8[0x2c0 - 0x2a8] = {};
    u8 fences[KindCount][0x40] = {};             // +0x2c0: NVNsync
    u8 unk440[0x480 - 0x440] = {};
    u8 overlapMode = 0;                          // +0x480: the usual one

    /// Begins a list of GpuJobs
    s32 BeginList(DrawHolder& holder, u32 kind, s32 sortKey, bool isHead);
    /// The game's: BeginList(holder, kind, sortKey, true)
    GUEST_REPLACE(jobs_begin_list) s32 BeginList(DrawHolder& holder, u32 kind, s32 sortKey);
    /// Begins the frame's head lists across all queue kinds
    GUEST_REPLACE(frame_head_begin) void BeginHead(DrawHolder* pHolder);
    /// Ends the holder's list: it waits for the frame's submit, or is submitted now and fenced
    GUEST_REPLACE(job_gpu_sync) void EndList(DrawHolder& holder, u32 kind, s32 listIndex, bool submitsNow);
    /// Submits what the holder has recorded so far and records on
    GUEST_REPLACE(holder_submit) void Submit(DrawHolder& holder, bool flushes, bool finishes);
    /// All kinds' waiting lists, by their sort keys
    GUEST_REPLACE(frame_submit_queues) void SubmitWaiting();
    /// Flushes waiting lists, then submits one handle to the queue (the jobs the device's: GetGpuJobs())
    GUEST_REPLACE(submit_waiting_and_handle) static void SubmitWaitingAndHandle(void* pQueue, const u64* pHandle);
    /// The lists that have commands (the jobs the device's: GetGpuJobs())
    GUEST_REPLACE(layer_lists_submit) static void SubmitLists(u32 kind, const lyr::LayerList* const* ppLists, s32 count, bool flushes, bool finishes);

private:
    void SubmitNow(const DrawHolder& holder, const lyr::LayerList& list, u32 kind);
};
static_assert(NN_OFFSETOF(GpuJobs, kinds) == 0x8);
static_assert(NN_OFFSETOF(GpuJobs, flags) == 0x248);
static_assert(NN_OFFSETOF(GpuJobs, pRecorder) == 0x250);
static_assert(NN_OFFSETOF(GpuJobs, recordBank) == 0x280);
static_assert(NN_OFFSETOF(GpuJobs, submitMutex) == 0x288);
static_assert(NN_OFFSETOF(GpuJobs, fences) == 0x2c0);
static_assert(NN_OFFSETOF(GpuJobs::Kind, flags) == 0x58);
static_assert(NN_OFFSETOF(GpuJobs, overlapMode) == 0x480);

namespace ComputeListOption {
constexpr u32 InParent = 1u << 0;     // no list of its own (a WaitedA job always has one)
constexpr u32 NoOverlap = 1u << 1;
constexpr u32 Overlap = 1u << 2;
}  // namespace ComputeListOption

/// The holder records a job of the kind: into a list of its own, or on into the parent's (frame_compute_list_begin).
/// sortKey -1: the list's number
void BeginComputeList(DrawHolder& holder, DrawHolder* pParent, u32 kind, u32 options, s32 sortKey);
/// The holder's job ends (frame_list_end_submit)
GUEST_REPLACE(frame_list_end_submit) void EndComputeList(DrawHolder& holder);

/// How often each way of submitting ran (for the log)
struct SubmitCounts {
    u32 submittedNow = 0;
    u32 fenced = 0;
    u32 fenceWaits = 0;
    u32 putOnWaiting = 0;
    u32 sortedSubmits = 0;
    u32 sortedLists = 0;        // of all sorted submits
    u32 mostSortedLists = 0;    // of one
    u32 lockMisses = 0;         // sorted submits without the lock
    u32 layerSubmits = 0;
    u32 holderSubmits = 0;
    u32 flushes = 0;
    u32 finishes = 0;
};
extern SubmitCounts g_SubmitCounts;

GpuJobs& GetGpuJobs();
/// Submits one list (GpuJobs::SubmitLists of it alone)
GUEST_REPLACE(layer_list_submit) void SubmitLayerList(const lyr::LayerList* pList, u32 kind, bool flushes, bool finishes);

}  // namespace agl
