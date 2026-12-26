// A pass drawn into a view's list: the jobs recorded for its key called, or its items drawn
#include "gsys/gsys_PassJobs.h"

#include <algorithm>

#include "agl/agl_JobWork.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_FunctionObject.h"
#include "gsys/gsys_RenderJob.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "vk/vk_CommandList.h"

namespace gsys {

void RenderPassConfig::WaitDepthEvent(agl::DrawHolder& holder, u32 viewIndex) const {
    if (pEntries == nullptr || entryCount == 0) return;
    agl::ListEvent& event = pEntries[viewIndex < entryCount ? viewIndex : 0u].depthEvent;
    if (event.IsOfThisFrame()) event.Wait(holder);
}

namespace {

constexpr s32 kMaxJobs = 0xff;

void NotifyObserver(RmViewRecord& view, agl::DrawHolder& holder, s32 passKind, PassDrawEventKind kind) {
    if (engine::HasVirtuals(&view.observer, engine::pEmptyViewObserver)) return;
    PassDrawEvent event;
    event.pHolder = &holder.GetJobHolder();
    event.kind = kind;
    event.passKind = passKind;
    event.pOwner = &view;
    event.pOwner2 = &view;
    engine::Invoke(&view.observer, &event);
}

/// False: they were recorded for other targets than the pass has now (the first frame of a new size or format), and none is called
bool CallJobs(const PassKeyRecord& record, agl::DrawHolder& holder, bool isViewPass) {
    PassKeyJob** ppJobs = record.ppJobs;
    const s32 jobCount = record.jobCount;
    std::stable_sort(ppJobs, ppJobs + jobCount, [](const PassKeyJob* pA, const PassKeyJob* pB) { return pA->order < pB->order; });
    nn::gfx::NativeCommandList* commandLists[kMaxJobs];
    s32 count = 0;
    for (s32 i = 0; i < jobCount; ++i) {
        if (!NN_UTIL_HAS_ANY(ppJobs[i]->flags, PassKeyJobFlag::Recorded)) continue;
        if (count == kMaxJobs) engine::Fatal("gsys: a pass has more jobs than the engine's array holds");
        commandLists[count++] = ppJobs[i]->commandList.Get();
    }
    if (count == 0) return true;
    NvnCommandBufferObject* pCmd = holder.GetCommands();
    const nn::gfx::NativeCommandList* pList = nn::gfx::CommandBuffer(pCmd).GetOpenList();
    for (s32 i = 0; i < count; ++i) {
        if (vk::FitsPass(pList, commandLists[i])) continue;
        agl::JobWork::Drop(&record);
        return false;
    }
    if (isViewPass) agl::JobWork::Place(&record, holder);
    nn::gfx::CommandBuffer(pCmd).CallCommands(count, commandLists);
    return true;
}

void DrawPass(RmViewRecord& view, agl::DrawHolder& holder, const RenderPassKey& key, RenderQueue& queue, u32* pOut, bool isViewPass) {
    if (queue.recordCount < 1 || (queue.presentMask & key.itemMask) == 0) return;
    if ((view.flags & RmViewRecord::Flag_NoJobs) != 0) return;

    const PassKeyRecord* pRecord = FindPassKeyRecord(queue, key);
    if (pRecord != nullptr) {
        if (pRecord->jobCount < 1) return;
        if (CallJobs(*pRecord, holder, isViewPass)) {
            if (pOut != nullptr) *pOut = pRecord->outValue;
            return;
        }
    }

    NotifyObserver(view, holder, key.passKind, PassDrawEventKind::Begin);
    engine::InlinePassNote(&key, &holder, isViewPass, pRecord != nullptr);
    RecordPassInline(queue, holder, key, reinterpret_cast<JobPass&>(view), {.start = 0, .count = RenderJobRange::ToEnd}, 0, pOut,
                     view.pInlineArg);
    NotifyObserver(view, holder, key.passKind, PassDrawEventKind::End);
}

}  // namespace

bool CallPassJobs(RmViewRecord& view, agl::DrawHolder& holder, u32 pass) {
    RenderPassEntry& entry = view.passes[pass];
    if (!NN_UTIL_HAS_ANY(entry.flags, RenderPassEntryFlag::On)) return false;
    RenderQueue& queue = view.pQueues[GetPassQueueIndex(static_cast<s32>(pass), view.flags54dc)];
    DrawPass(view, holder, entry.key, queue, &entry.out, true);
    return true;
}

void DrawPassKey(RmViewRecord& view, agl::DrawHolder& holder, const PassCallKey& key) {
    DrawPass(view, holder, key.key, *key.pQueue, key.pOut, false);
}

}  // namespace gsys
