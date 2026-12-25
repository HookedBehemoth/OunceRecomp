// What the CPU submits to the render manager's queues (agl::driver::DriverQueues): the compute lists' ends, the waiting
// lists, the frame's head lists
#include "agl/agl_ComputeList.h"

#include <limits>

#include "agl/agl_GameLayer.h"
#include "agl/agl_GpuEvent.h"
#include "engine/engine_System.h"
#include "gsys/gsys_DynamicResolution.h"
#include "nn/os/os_Mutex.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/gfx/gfx_Queue.h"
#include "nn/gfx/gfx_ResourceBackend.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

namespace {

constexpr s32 kMaxLists = 0x100;

void Count(u32& counter, u32 amount = 1) { __atomic_fetch_add(&counter, amount, __ATOMIC_RELAXED); }

/// What the lists that have commands recorded
struct RecordedLists {
    s32 count = 0;
    nn::gfx::NativeCommandList* values[kMaxLists];

    void Add(const lyr::LayerList& list) {
        if (!NN_UTIL_HAS_ANY(list.flags, agl::lyr::CommandListFlag::HasCommands)) return;
        if (count == kMaxLists) engine::Fatal("agl::driver::DriverQueues: more lists than the engine's array holds");
        values[count++] = list.recorded.Get();
    }
};

/// By the sort keys, equal ones stay in their order
void Sort(sead::PtrArray<lyr::LayerList>& lists) {
    for (s32 i = 1; i < lists.size(); ++i) {
        lyr::LayerList* pList = lists[i];
        s32 place = i;
        for (; place > 0 && pList->sortKey < lists[place - 1]->sortKey; --place) lists[place] = lists[place - 1];
        lists[place] = pList;
    }
}

}  // namespace

SubmitCounts g_SubmitCounts;

driver::DriverQueues& GetDriverQueues() { return GetRenderManager().driverQueues; }

void SubmitLayerList(const lyr::LayerList* pList, u32 kind, bool flushes, bool finishes) {
    driver::DriverQueues::SubmitLists(kind, &pList, 1, flushes, finishes);
}

void EndComputeList(DrawHolder& holder) {
    const u32 kind = holder.jobKind;
    const bool isWaited = kind == DrawHolder::Job_WaitedA || kind == DrawHolder::Job_WaitedB;
    if (holder.pLastList != nullptr) {
        GetDriverQueues().EndList(holder, kind, holder.listIndex, isWaited);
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

namespace driver {

void QueueSlot::Submit(s32 count, nn::gfx::NativeCommandList* const* ppLists, bool flushes, bool finishes) const {
    nn::gfx::Queue queue(pQueue);
    nn::os::LockMutex(pMutex);
    queue.SubmitCommands(count, ppLists);
    if (finishes) {
        Count(g_SubmitCounts.finishes);
        queue.Finish();
    } else if (flushes) {
        Count(g_SubmitCounts.flushes);
        queue.Flush();
    }
    nn::os::UnlockMutex(pMutex);
}

void QueueSlot::Submit(const nn::gfx::CommandListRef& list, bool flushes, bool finishes) const {
    nn::gfx::NativeCommandList* pList = list.Get();
    Submit(1, &pList, flushes, finishes);
}

void DriverQueues::SubmitNow(const DrawHolder& holder, const lyr::LayerList& list, u32 queue) {
    constexpr u32 kFenceAllCommands = 0;
    constexpr u64 kForever = ~0ull;
    if (NN_UTIL_HAS_ANY(list.flags, agl::lyr::CommandListFlag::HasCommands) && queues[queue].CanSubmit()) {
        Count(g_SubmitCounts.submittedNow);
        queues[queue].Submit(list.recorded, true, false);
    }
    if (nn::util::HasAny(submitFlags, SubmitFlag::NoFence)) return;
    const QueueSlot& fenced = queues[holder.jobKind];
    if (fenced.pQueue == nullptr || !nn::util::HasAny(fenced.flags, QueueSlotFlag::Fences)) return;
    NvnSyncObject* pFence = &fences[holder.jobKind];
    Count(g_SubmitCounts.fenced);
    nn::gfx::Queue nvnQueue(fenced.pQueue);
    nvnQueue.FenceSync(pFence, kFenceAllCommands, nn::util::HasAny(fenced.flags, QueueSlotFlag::FlushFence) ? 1u : 0u);
    nvnQueue.Flush();
    if (!nn::util::HasAny(submitFlags, SubmitFlag::WaitFence)) return;
    Count(g_SubmitCounts.fenceWaits);
    nn::gfx::Sync::Wait(pFence, kForever);
}

void DriverQueues::EndList(DrawHolder& holder, u32 queue, s32 listIndex, bool submitsNow) {
    lyr::LayerList& list = pRecorder->End(holder, listIndex);
    if (submitsNow) {
        SubmitNow(holder, list, queue);
        return;
    }
    if (!NN_UTIL_HAS_ANY(list.flags, agl::lyr::CommandListFlag::HasCommands)) return;
    Count(g_SubmitCounts.putOnWaiting);
    sead::PtrArray<lyr::LayerList>& waiting = queues[queue].waiting[recordBank];
    const s32 place = __atomic_fetch_add(&waiting.mPtrNum, 1, __ATOMIC_ACQ_REL);
    if (place < waiting.capacity()) waiting[place] = &list;
}

void DriverQueues::Submit(DrawHolder& holder, bool flushes, bool finishes) {
    nn::gfx::CommandBuffer cmd(holder.pCommands);
    Count(g_SubmitCounts.holderSubmits);
    queues[holder.jobKind].Submit(cmd.EndRecording(), flushes, finishes);
    holder.pCommands->reserved[0x10] = 1;   // (the word the engine sets in an NVN command buffer before it calls lists)
    cmd.ContinueRecording();
}

void DriverQueues::SubmitWaiting() {
    // (the engine goes on without the lock when another thread has it)
    const bool isLocked = nn::os::TryLockMutex(&submitMutex);
    if (!isLocked) Count(g_SubmitCounts.lockMisses);
    for (QueueSlot& queue : queues) {
        sead::PtrArray<lyr::LayerList>& waiting = queue.waiting[submitBank];
        Sort(waiting);
        if (!waiting.empty() && queue.CanSubmit()) {
            RecordedLists lists;
            for (const lyr::LayerList* pList : waiting) lists.Add(*pList);
            if (lists.count > 0) {
                Count(g_SubmitCounts.sortedSubmits);
                Count(g_SubmitCounts.sortedLists, static_cast<u32>(lists.count));
                if (static_cast<u32>(lists.count) > g_SubmitCounts.mostSortedLists) g_SubmitCounts.mostSortedLists = static_cast<u32>(lists.count);
                queue.Submit(lists.count, lists.values, true, false);
            }
        }
        waiting.clear();
    }
    if (isLocked) nn::os::UnlockMutex(&submitMutex);
}

void DriverQueues::SubmitWaitingAndFrame(NvnQueueObject* pQueue, const nn::gfx::CommandListRef* pFrame) {
    GetDriverQueues().SubmitWaiting();
    nn::gfx::Queue::SubmitCommands(pQueue, *pFrame);
}

void DriverQueues::SubmitLists(u32 queue, const lyr::LayerList* const* ppLists, s32 count, bool flushes, bool finishes) {
    QueueSlot& slot = GetDriverQueues().queues[queue];
    if (count <= 0 || !slot.CanSubmit()) return;
    RecordedLists lists;
    for (s32 i = 0; i < count; ++i) lists.Add(*ppLists[i]);
    if (lists.count <= 0) return;
    Count(g_SubmitCounts.layerSubmits);
    slot.Submit(lists.count, lists.values, flushes, finishes);
}

void DriverQueues::BeginHead(DrawHolder* pHolder) {
    constexpr u32 kCounterTimestamp = 0x10;
    constexpr u32 kPriorityHigh = 0x21;
    constexpr u32 kPriorityNormal = 0x20;

    nn::os::TryLockMutex(&submitMutex);
    ListEvent headEvent;
    nn::os::InitializeMutex(&headEvent.mutex, 1, 0);
    headEvent.Begin();

    GraphicsDevice& device = GetGraphicsDevice();
    GpuEventManager& eventMgr = GpuEventManager::Get();
    const u16 eventMgrFlags = reinterpret_cast<const u16*>(&eventMgr)[0x270 / 2];

    for (u32 i = 0; i < QueueCount; ++i) {
        QueueSlot& slot = queues[i];
        if (nn::util::HasAny(slot.flags, QueueSlotFlag::NoFragmentInterlock)) {
            if (pLastReport != nullptr) lastTimestamp = pLastReport->ReadNanoseconds();
            pLastReport = pCurrentReport;
            if (pTimestamps != nullptr) {
                pCurrentReport = &pTimestamps->top.TakeNext();
                nn::gfx::CommandBuffer(pHolder->pCommands).ReportCounter(kCounterTimestamp, pCurrentReport->gpuAddress);
            } else {
                pCurrentReport = nullptr;
            }
            if (nn::util::HasAny(flags, DriverFlag::RestoreOverlap)) {
                nn::gfx::CommandBuffer(pHolder->pCommands).SetComputeOverlapMode(overlapMode);
                pHolder->flags187 &= static_cast<u8>(~DrawHolder::Flag187_OverlapSet);
            }
            if (nn::util::HasAny(flags, DriverFlag::HeadSignalEvent)) {
                headEvent.Signal(*pHolder);
            }
        }

        if (slot.pQueue != nullptr && nn::util::HasAny(flags, DriverFlag::HeadAny)) {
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
            if (nn::util::HasAny(flags, DriverFlag::HeadWaitEvent) && !nn::util::HasAny(slot.flags, QueueSlotFlag::NoHeadWait)) {
                headEvent.Wait(headHolder);
            }
            if ((nn::util::HasAny(flags, DriverFlag::HeadInitPools) && nn::util::HasAny(slot.flags, QueueSlotFlag::WithPrimaryQueue)) ||
                (nn::util::HasAny(flags, DriverFlag::HeadInitScratch) && nn::util::HasAny(slot.flags, QueueSlotFlag::QueueFlag4))) {
                nn::gfx::CommandBuffer cmd(headHolder.pCommands);
                cmd.SetSamplerPool(&device.samplerPool);
                cmd.SetTexturePool(&device.texturePool);
                if (nn::util::HasAny(slot.flags, QueueSlotFlag::WithPrimaryQueue)) {
                    if (device.scratchSize != 0) cmd.SetShaderScratchMemory(device.pScratchPool, 0, device.scratchSize);
                    cmd.SetComputeWorkloadPriority(nn::util::HasAny(slot.flags, QueueSlotFlag::ComputeHighPriority) ? kPriorityHigh : kPriorityNormal);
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

}  // namespace driver
}  // namespace agl
