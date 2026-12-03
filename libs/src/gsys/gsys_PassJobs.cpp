// A pass drawn into a view's list: the jobs recorded for its key called, or its items drawn
#include "gsys/gsys_PassJobs.h"

#include <algorithm>

#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderJob.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

constexpr usize kVirtual_Invoke = 0;
constexpr usize kVirtual_IsBound = 0x10 / 8;
constexpr s32 kMaxJobs = 0xff;
constexpr s32 kEvent_Begin = 0;
constexpr s32 kEvent_End = 4;

void NotifyObserver(RmViewRecord& view, agl::DrawHolder& holder, s32 passKind, s32 kind) {
    const engine::Calls& calls = engine::GetCalls();
    if ((calls.delegate_is_bound(engine::GetVirtual(&view.observer, kVirtual_IsBound), &view.observer) & 1) == 0) return;
    PassDrawEvent event;
    event.pHolder = &holder.GetJobHolder();
    event.kind = kind;
    event.passKind = passKind;
    event.pOwner = &view;
    event.pOwner2 = &view;
    calls.delegate_invoke(engine::GetVirtual(&view.observer, kVirtual_Invoke), &view.observer, &event);
}

/// The word the engine sets in the NVN command buffer before it calls lists (meaning unknown; inlined NVN code)
void MarkCallsLists(void* pCmd) { static_cast<u8*>(pCmd)[0x10] = 1; }

void CallJobs(const PassKeyRecord& record, RmViewRecord& view, agl::DrawHolder& holder, bool isViewPass) {
    PassKeyJob** ppJobs = record.ppJobs;
    const s32 jobCount = record.jobCount;
    std::stable_sort(ppJobs, ppJobs + jobCount, [](const PassKeyJob* pA, const PassKeyJob* pB) { return pA->order < pB->order; });
    u64 commandLists[kMaxJobs];
    s32 count = 0;
    for (s32 i = 0; i < jobCount; ++i) {
        if ((ppJobs[i]->flags & PassKeyJob::Flag_Recorded) == 0) continue;
        if (count == kMaxJobs) engine::GetCalls().fatal("gsys: a pass has more jobs than the engine's array holds");
        commandLists[count++] = ppJobs[i]->commandList;
    }
    if (count == 0) return;
    void* pCmd = holder.GetCommands();
    MarkCallsLists(pCmd);
    if (isViewPass) engine::GetCalls().job_work_place(&view, &holder);
    nvn::GetProcs().CommandBufferCallCommands(pCmd, count, commandLists);
}

void DrawPass(RmViewRecord& view, agl::DrawHolder& holder, const RenderPassKey& key, RenderQueue& queue, u32* pOut, bool isViewPass) {
    if (queue.recordCount < 1 || (queue.presentMask & key.itemMask) == 0) return;
    if ((view.flags & RmViewRecord::Flag_NoJobs) != 0) return;

    if (const PassKeyRecord* pRecord = FindPassKeyRecord(queue, key)) {
        if (pRecord->jobCount < 1) return;
        CallJobs(*pRecord, view, holder, isViewPass);
        if (pOut != nullptr) *pOut = pRecord->outValue;
        return;
    }

    NotifyObserver(view, holder, key.passKind, kEvent_Begin);
    engine::GetCalls().inline_pass_note(&key, &holder, isViewPass ? 1 : 0);
    RecordPassInline(queue, holder, key, reinterpret_cast<JobPass&>(view), {.start = 0, .count = RenderJobRange::ToEnd}, 0, pOut,
                     view.pInlineArg);
    NotifyObserver(view, holder, key.passKind, kEvent_End);
}

}  // namespace

bool CallPassJobs(RmViewRecord& view, agl::DrawHolder& holder, u32 pass) {
    RenderPassEntry& entry = view.passes[pass];
    if ((entry.flags & RenderPassEntry::Flag_On) == 0) return false;
    RenderQueue& queue = view.pQueues[GetPassQueueIndex(static_cast<s32>(pass), view.flags54dc)];
    DrawPass(view, holder, entry.key, queue, &entry.out, true);
    return true;
}

void DrawPassKey(RmViewRecord& view, agl::DrawHolder& holder, const PassCallKey& key) {
    DrawPass(view, holder, key.key, *key.pQueue, key.pOut, false);
}

}  // namespace gsys
