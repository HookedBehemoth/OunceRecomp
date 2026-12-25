// The frame's jobs: the effects' groups, the depth grids' read back, the clocks, the listener's

#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Thread.h"
#include "nn/vfx/vfx_System.h"

namespace gsys {

void PipelineObject38::SetState(bool isOn) {
    if (((pWords->flags & Words::Flag_State) != 0) == isOn) return;
    pWords->flags = (pWords->flags & ~Words::Flag_State) | (isOn ? Words::Flag_State : 0);
    flags21 |= Flag21_Changed;
    pWords->changed |= Words::Changed_State;
}

void PipelineObject3300::Request() {
    if (NN_UTIL_HAS_ANY(flags241, PipelineObject3300Flag::Off | PipelineObject3300Flag::Listed) || unk20 < 1) return;
    if (!NN_UTIL_HAS_ANY(pQueue->flags, PipelineRequestQueueFlag::TakesGroups)) return;
    PipelineRequestList& list = pQueue->lists[listIndex];
    const s32 index = nn::os::AtomicRef<s32>(list.count).fetch_add(1);
    if (index < list.capacity) list.ppItems[index] = this;
    flags241 = flags241 | PipelineObject3300Flag::Listed;
}

void RenderPipeline::RegisterEffects() {
    VfxManager& manager = *GetPipelineVfxManager();
    pEffects->pPipeline = this;
    for (u32& views : pEffects->groupViews) views = 0;

    for (s32 i = 0; i < viewCount; ++i) {
        const RmViewShadowHolder& holder = *pViews[i].pShadowHolder;
        if (holder.vfxGroupCount < 0) continue;
        pEffects->AddGroup(manager, manager.pSystem->GetLastGroup(), i);
        for (s32 k = 0; k < holder.vfxGroupCount; ++k) {
            pEffects->AddGroup(manager, holder.vfxGroups[k < RmViewShadowHolder::MaxVfxGroups ? k : 0], i);
        }
    }
    pEffects->UpdateGroups();
}

void RenderPipeline::BeginDepthReadBack() {
    if (pObject32f8 != nullptr) UpdateObject32f8(pObject32f8);
    if (pSnapshot != nullptr && pOptions->snapShot == 1) UpdateObject3b68(*pSnapshot);

    bool isReadBack = false;
    bool object38State = false;
    for (s32 i = 0; i < viewCount; ++i) {
        RmViewRecord& view = pViews[i];
        const u32 slot = view.viewSlot;
        agl::DepthBufferEx& depthBuffer = pPassConfig->GetEntry(slot).depthBuffer;
        const RmViewRecord& slotView = pViews[slot < static_cast<u32>(viewCount) ? slot : 0];
        if (pDeferredOptions->zPrePass == 1 && (slotView.flags54dc & RmViewRecord::Flag54dc_ZPrePass) != 0) {
            object38State |= (pOptions->zPrePassSelectable & 1) != 0;
        }
        isReadBack |= NN_UTIL_HAS_ANY(depthBuffer.flags08, agl::DepthBufferExFlag::ReadDepthGrid);
        view.smallBlock.pOcclusion = NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::Occluder) ? &depthBuffer : nullptr;
    }
    SetOption1c8(0, isReadBack);
    SetOption1c8(1, pOcclusionQuery != nullptr && (pOptions->occlusionQuery & 1) != 0);
    pObject38->SetState(object38State);
    pObject3300->Request();
}

void RenderPipeline::AdvanceClocks(f32 frameStep) {
    const bool isStopped = NN_UTIL_HAS_ANY(flags3b14, PipelineFlag3b14::StopClocks) && !NN_UTIL_HAS_ANY(flags3b18, PipelineFlag3b18::KeepClocks);
    clockStep = frameStep * (isStopped ? 0.0f : timeScale);
    for (SceneClock& clock : clocks) clock.Advance(clockStep);
    envObjects.lodScale = clockStep;
    shadowModule.frameStep = clockStep;
    itemRenderer.frameStep = clockStep;
}

void RenderPipeline::RunFrameJobs(f32 frameStep, RenderViewUpdateArg& arg) {
    nn::os::AtomicRef<s32> claims(frameJobClaims);
    for (s32 job = claims.fetch_add(1); job < FrameJob_Count; job = claims.fetch_add(1)) {
        if (job == FrameJob_Effects) {
            RegisterEffects();
        } else if (job == FrameJob_DepthReadBack) {
            BeginDepthReadBack();
        } else if (job == FrameJob_Clocks) {
            AdvanceClocks(frameStep);
        } else if (pListener != nullptr) {
            pListener->OnFrameJob(0, *this, job - FrameJob_Listener);
        }
        arg.jobCount += 1;
        nn::os::YieldThread();
    }
    if (static_cast<s32>(arg.jobCount) < 1) return;
    const s32 others = FrameJob_Count - static_cast<s32>(arg.jobCount);
    if (nn::os::AtomicRef<s32>(frameJobsDone).fetch_add(static_cast<s32>(arg.jobCount)) != others) return;
    arg.unk08 = 1;
    flags3b1c = flags3b1c | PipelineFlag3b1c::FrameJobsDone;
}

}  // namespace gsys
