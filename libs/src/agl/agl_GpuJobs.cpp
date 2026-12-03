// What the CPU submits to the NVN queues
#include "agl/agl_ComputeList.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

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
        if (count == kMaxHandles) engine::GetCalls().fatal("agl::GpuJobs: more lists than the engine's array holds");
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

}  // namespace

SubmitCounts g_SubmitCounts;

GpuJobs& GetGpuJobs() { return reinterpret_cast<GpuJobs&>(GetRenderManager().jobs); }

void GpuJobs::Kind::Submit(s32 handleCount, const u64* pHandles, bool flushes, bool finishes) const {
    const engine::Calls& calls = engine::GetCalls();
    const nvn::Procs& nvn = nvn::GetProcs();
    calls.lock_mutex(pMutex);
    nvn.QueueSubmitCommands(pQueue, handleCount, pHandles);
    if (finishes) {
        Count(g_SubmitCounts.finishes);
        nvn.QueueFinish(pQueue);
    } else if (flushes) {
        Count(g_SubmitCounts.flushes);
        nvn.QueueFlush(pQueue);
    }
    calls.unlock_mutex(pMutex);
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
    const nvn::Procs& nvn = nvn::GetProcs();
    void* pFence = fences[holder.jobKind];
    Count(g_SubmitCounts.fenced);
    nvn.QueueFenceSync(fenced.pQueue, pFence, kFenceAllCommands, (fenced.flags & Kind::Flag_FenceOption) != 0 ? 1u : 0u);
    nvn.QueueFlush(fenced.pQueue);
    if ((overlapFlags & SubmitFlag_WaitFence) == 0) return;
    Count(g_SubmitCounts.fenceWaits);
    nvn.SyncWait(pFence, kForever);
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
    const nvn::Procs& nvn = nvn::GetProcs();
    Count(g_SubmitCounts.holderSubmits);
    const u64 handle = nvn.CommandBufferEndRecording(holder.pCommands);
    kinds[holder.jobKind].Submit(1, &handle, flushes, finishes);
    static_cast<u8*>(holder.pCommands)[0x10] = 1;   // (the word the engine sets in an NVN command buffer before it calls lists)
    nvn.CommandBufferBeginRecording(holder.pCommands);
}

void GpuJobs::SubmitWaiting() {
    const engine::Calls& calls = engine::GetCalls();
    // (the engine goes on without the lock when another thread has it)
    const bool isLocked = calls.try_lock_mutex(&submitMutex) != 0;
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
    if (isLocked) calls.unlock_mutex(&submitMutex);
}

void GpuJobs::SubmitLists(u32 kind, const lyr::LayerList* const* ppLists, s32 count, bool flushes, bool finishes) {
    if (count <= 0 || !kinds[kind].CanSubmit()) return;
    Handles handles;
    for (s32 i = 0; i < count; ++i) handles.Add(*ppLists[i]);
    if (handles.count <= 0) return;
    Count(g_SubmitCounts.layerSubmits);
    kinds[kind].Submit(handles.count, handles.values, flushes, finishes);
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

}  // namespace agl
