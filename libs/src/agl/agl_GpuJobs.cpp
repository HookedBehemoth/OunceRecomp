// What the CPU submits to the NVN queues
#include "agl/agl_ComputeList.h"

#include <limits>

#include "agl/agl_GameLayer.h"
#include "agl/agl_GpuEvent.h"
#include "engine/engine_System.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

namespace {

constexpr s32 kMaxHandles = 0x100;

void Count(u32& counter, u32 amount = 1) { __atomic_fetch_add(&counter, amount, __ATOMIC_RELAXED); }

/// The handles of the lists that have commands
struct Handles {
    s32 count = 0;
    u64 values[kMaxHandles];

    void Add(const lyr::LayerList& list) {
        if ((list.flags & lyr::LayerList::Flag_HasCommands) == 0) return;
        if (count == kMaxHandles) engine::Fatal("agl::GpuJobs: more lists than the engine's array holds");
        values[count++] = list.commandHandle;
    }
};

/// By the sort keys, equal ones stay in their order
void Sort(lyr::LayerList** ppLists, s32 count) {
    for (s32 i = 1; i < count; ++i) {
        lyr::LayerList* pList = ppLists[i];
        s32 place = i;
        for (; place > 0 && pList->sortKey < ppLists[place - 1]->sortKey; --place) ppLists[place] = ppLists[place - 1];
        ppLists[place] = pList;
    }
}

void InvalidateReport(const GpuJobs::TimestampReport& report) {
    constexpr u64 kCacheLine = 0x40;
    if (report.pPool == nullptr ||
        !NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(report.pPool), nn::gfx::NvnMemoryPoolFlags::CpuCached))
        return;
    const u64 first = nn::util::AlignDown(report.offset, kCacheLine);
    const u64 end = nn::util::AlignUp(report.offset + 0x10, kCacheLine);
    nn::gfx::MemoryPool::InvalidateMappedRange(report.pPool, static_cast<s64>(first), end - first);
}

const void* GetReportData(const GpuJobs::TimestampReport& report) {
    const u8* pBase = nullptr;
    if (report.ppMemory != nullptr) {
        if (const u8* pMem = report.ppMemory[0x10 / 8]; pMem != nullptr) {
            pBase = *reinterpret_cast<const u8* const*>(pMem + 0x100);
        }
    }
    return pBase != nullptr ? pBase + report.offset : nullptr;
}

}  // namespace

SubmitCounts g_SubmitCounts;

GpuJobs& GetGpuJobs() { return reinterpret_cast<GpuJobs&>(GetRenderManager().jobs); }

void GpuJobs::Kind::Submit(s32 handleCount, const u64* pHandles, bool flushes, bool finishes) const {
    nn::gfx::Queue queue(pQueue);
    nn::os::LockMutex(static_cast<nn::os::MutexType*>(pMutex));
    queue.SubmitCommands(handleCount, pHandles);
    if (finishes) {
        Count(g_SubmitCounts.finishes);
        queue.Finish();
    } else if (flushes) {
        Count(g_SubmitCounts.flushes);
        queue.Flush();
    }
    nn::os::UnlockMutex(static_cast<nn::os::MutexType*>(pMutex));
}

void GpuJobs::SubmitNow(const DrawHolder& holder, const lyr::LayerList& list, u32 kind) {
    constexpr u32 kFenceAllCommands = 0;
    constexpr u64 kForever = ~0ull;
    if ((list.flags & lyr::LayerList::Flag_HasCommands) != 0 && kinds[kind].CanSubmit()) {
        Count(g_SubmitCounts.submittedNow);
        kinds[kind].Submit(1, &list.commandHandle, true, false);
    }
    if ((overlapFlags & SubmitFlag_NoFence) != 0) return;
    const Kind& fenced = kinds[holder.jobKind];
    if (fenced.pQueue == nullptr || (fenced.flags & Kind::Flag_Fences) == 0) return;
    NvnSyncObject* pFence = &fences[holder.jobKind];
    Count(g_SubmitCounts.fenced);
    nn::gfx::Queue queue(fenced.pQueue);
    queue.FenceSync(pFence, kFenceAllCommands, (fenced.flags & Kind::Flag_FenceOption) != 0 ? 1u : 0u);
    queue.Flush();
    if ((overlapFlags & SubmitFlag_WaitFence) == 0) return;
    Count(g_SubmitCounts.fenceWaits);
    nn::gfx::Sync::Wait(pFence, kForever);
}

void GpuJobs::EndList(DrawHolder& holder, u32 kind, s32 listIndex, bool submitsNow) {
    lyr::LayerList& list = pRecorder->End(holder, listIndex);
    if (submitsNow) {
        SubmitNow(holder, list, kind);
        return;
    }
    if ((list.flags & lyr::LayerList::Flag_HasCommands) == 0) return;
    Count(g_SubmitCounts.putOnWaiting);
    WaitingLists& waiting = kinds[kind].waiting[recordBank];
    const s32 place = __atomic_fetch_add(&waiting.count, 1, __ATOMIC_ACQ_REL);
    if (place < waiting.capacity) waiting.ppLists[place] = &list;
}

void GpuJobs::Submit(DrawHolder& holder, bool flushes, bool finishes) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    Count(g_SubmitCounts.holderSubmits);
    const u64 handle = cmd.EndRecording();
    kinds[holder.jobKind].Submit(1, &handle, flushes, finishes);
    holder.pCommands->reserved[0x10] = 1;   // (the word the engine sets in an NVN command buffer before it calls lists)
    cmd.BeginRecording();
}

void GpuJobs::SubmitWaiting() {
    // (the engine goes on without the lock when another thread has it)
    const bool isLocked = nn::os::TryLockMutex(&submitMutex);
    if (!isLocked) Count(g_SubmitCounts.lockMisses);
    for (Kind& kind : kinds) {
        WaitingLists& waiting = kind.waiting[submitBank];
        Sort(waiting.ppLists, waiting.count);
        if (waiting.count > 0 && kind.CanSubmit()) {
            Handles handles;
            for (s32 i = 0; i < waiting.count; ++i) handles.Add(*waiting.ppLists[i]);
            if (handles.count > 0) {
                Count(g_SubmitCounts.sortedSubmits);
                Count(g_SubmitCounts.sortedLists, static_cast<u32>(handles.count));
                if (static_cast<u32>(handles.count) > g_SubmitCounts.mostSortedLists) g_SubmitCounts.mostSortedLists = static_cast<u32>(handles.count);
                kind.Submit(handles.count, handles.values, true, false);
            }
        }
        waiting.count = 0;
    }
    if (isLocked) nn::os::UnlockMutex(&submitMutex);
}

void GpuJobs::SubmitWaitingAndHandle(NvnQueueObject* pQueue, const u64* pHandle) {
    GetGpuJobs().SubmitWaiting();
    nn::gfx::Queue::SubmitCommands(pQueue, 1, pHandle);
}

void GpuJobs::SubmitLists(u32 kind, const lyr::LayerList* const* ppLists, s32 count, bool flushes, bool finishes) {
    Kind& queue = GetGpuJobs().kinds[kind];
    if (count <= 0 || !queue.CanSubmit()) return;
    Handles handles;
    for (s32 i = 0; i < count; ++i) handles.Add(*ppLists[i]);
    if (handles.count <= 0) return;
    Count(g_SubmitCounts.layerSubmits);
    queue.Submit(handles.count, handles.values, flushes, finishes);
}

void SubmitLayerList(const lyr::LayerList* pList, u32 kind, bool flushes, bool finishes) {
    GpuJobs::SubmitLists(kind, &pList, 1, flushes, finishes);
}

void EndComputeList(DrawHolder& holder) {
    const u32 kind = holder.jobKind;
    const bool isWaited = kind == DrawHolder::Job_WaitedA || kind == DrawHolder::Job_WaitedB;
    if (holder.pLastList != nullptr) {
        GetGpuJobs().EndList(holder, kind, holder.listIndex, isWaited);
    } else {
        holder.pList = nullptr;
        holder.pCommands = GetGraphicsDevice().pImmediateCommands;
    }
    if (isWaited) {
        holder.flags187 |= DrawHolder::Flag187_WaitedJob;
    } else {
        holder.jobKind = 0;
        holder.flags187 &= static_cast<u8>(~DrawHolder::Flag187_Submit);
    }
}

void GpuJobs::BeginHead(DrawHolder* pHolder) {
    constexpr u32 kCounterTimestamp = 0x10;
    constexpr u32 kPriorityHigh = 0x21;
    constexpr u32 kPriorityNormal = 0x20;
    constexpr u16 kKindMaskNoWait = 0x12;

    nn::os::TryLockMutex(&submitMutex);
    ListEvent headEvent;
    nn::os::InitializeMutex(&headEvent.mutex, 1, 0);
    headEvent.Begin();

    GraphicsDevice& device = GetGraphicsDevice();
    GpuEventManager& eventMgr = GpuEventManager::Get();
    const u16 eventMgrFlags = reinterpret_cast<const u16*>(&eventMgr)[0x270 / 2];

    for (u32 i = 0; i < KindCount; ++i) {
        Kind& kind = kinds[i];
        if ((kind.flags & Kind::Flag_HeadTimestamps) != 0) {
            if (pLastReport != nullptr) {
                InvalidateReport(*pLastReport);
                const void* pData = GetReportData(*pLastReport);
                const u64 ts = nn::gfx::GetResourceBackend().DeviceGetTimestampInNanoseconds(device.pGfxDevice, pData);
                InvalidateReport(*pLastReport);
                lastTimestamp = ts;
            }
            pLastReport = pCurrentReport;
            if (pTimestampRing != nullptr) {
                const u32 idx = __atomic_fetch_add(&pTimestampRing->next, 1, __ATOMIC_ACQ_REL);
                const u32 slot = pTimestampRing->count != 0 ? (idx % pTimestampRing->count) : 0u;
                pCurrentReport = &pTimestampRing->pReports[slot];
                nn::gfx::CommandBuffer(pHolder->pCommands).ReportCounter(kCounterTimestamp, pCurrentReport->gpuAddress);
            } else {
                pCurrentReport = nullptr;
            }
            if ((flags & Flag_RestoreOverlap) != 0) {
                nn::gfx::CommandBuffer(pHolder->pCommands).SetComputeOverlapMode(overlapMode);
                pHolder->flags187 &= static_cast<u8>(~DrawHolder::Flag187_OverlapSet);
            }
            if ((flags & Flag_HeadSignalEvent) != 0) {
                headEvent.Signal(*pHolder);
            }
        }

        if (kind.pQueue != nullptr && (flags & Flag_HeadAny) != 0) {
            DrawHolder headHolder;
            if (i == 3 || ((eventMgrFlags & 1u) != 0 && ((1u << i) & 0x36u) != 0)) {
                headHolder.jobKind = static_cast<u8>(i);
                const s32 sortKey = (pHolder != nullptr && pHolder->pLastList != nullptr) ? pHolder->pLastList->sortKey
                                                                                           : std::numeric_limits<s32>::min();
                headHolder.listIndex = static_cast<s16>(BeginList(headHolder, i, sortKey, true));

                u8 mode = overlapMode;
                if ((eventMgr.flags & (1u << 6)) != 0) mode = 1;
                if ((eventMgr.flags & (1u << 5)) != 0) mode = 0;
                // (the overlap mode is the caller's holder's: set on its commands, and its flag says so)
                const bool overlapChanged = mode != overlapMode || (eventMgrFlags & (1u << 3)) != 0;
                if (overlapChanged || ((eventMgrFlags & (1u << 2)) != 0 && (pHolder->flags187 & DrawHolder::Flag187_OverlapSet) != 0)) {
                    nn::gfx::CommandBuffer(pHolder->pCommands).SetComputeOverlapMode(mode);
                    if (overlapChanged) pHolder->flags187 |= DrawHolder::Flag187_OverlapSet;
                    else pHolder->flags187 &= static_cast<u8>(~DrawHolder::Flag187_OverlapSet);
                }
            } else if (pHolder != nullptr) {
                headHolder.pList = pHolder->pList;
                headHolder.pCommands = pHolder->pCommands;
            }

            headHolder.flags187 |= DrawHolder::Flag187_Submit;
            if ((flags & Flag_HeadWaitEvent) != 0 && (kind.flags & kKindMaskNoWait) == 0) {
                headEvent.Wait(headHolder);
            }
            if (((flags & Flag_HeadInitPools) != 0 && (kind.flags & Kind::Flag_HeadPools) != 0) ||
                ((flags & Flag_HeadInitScratch) != 0 && (kind.flags & Kind::Flag_HeadScratch) != 0)) {
                nn::gfx::CommandBuffer cmd(headHolder.pCommands);
                cmd.SetSamplerPool(&device.samplerPool);
                cmd.SetTexturePool(&device.texturePool);
                if ((kind.flags & Kind::Flag_HeadPools) != 0) {
                    if (device.scratchSize != 0) cmd.SetShaderScratchMemory(device.pScratchPool, 0, device.scratchSize);
                    cmd.SetComputeWorkloadPriority((kind.flags & Kind::Flag_ComputeHighPriority) != 0 ? kPriorityHigh : kPriorityNormal);
                }
            }

            EndComputeList(headHolder);
            // (conservative raster off only when the head's list set it: its holder's end, as the game inlines it)
            if (headHolder.rasterMode != 0 || headHolder.rasterBits != DrawHolder::Raster_Off) {
                GetRenderManager().SetConservativeRaster(headHolder, 0, DrawHolder::Raster_Off);
                headHolder.rasterMode = 0;
                headHolder.rasterBits = DrawHolder::Raster_Off;
            }
            if ((headHolder.flags187 & DrawHolder::Flag187_Finish) != 0) FinishHolder(&headHolder);
            if ((headHolder.flags187 & DrawHolder::Flag187_Submit) != 0) {
                const bool isWaited = headHolder.jobKind == DrawHolder::Job_WaitedA || headHolder.jobKind == DrawHolder::Job_WaitedB;
                if (headHolder.pLastList != nullptr) {
                    EndList(headHolder, headHolder.jobKind, headHolder.listIndex, isWaited);
                } else {
                    headHolder.pCommands = device.pImmediateCommands;
                    headHolder.pList = nullptr;
                }
                if (isWaited) {
                    headHolder.flags187 |= DrawHolder::Flag187_WaitedJob;
                } else {
                    headHolder.jobKind = 0;
                    headHolder.flags187 &= static_cast<u8>(~DrawHolder::Flag187_Submit);
                }
            }
        }
    }

    submitBank = recordBank;
    nn::os::UnlockMutex(&submitMutex);
    nn::os::FinalizeMutex(&headEvent.mutex);
}

}  // namespace agl
