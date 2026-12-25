// The pipeline's views update, and the listener's jobs handed on to their handlers.
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

template <typename Event>
JobEventHandlerList<Event>& GetCoreList(JobEventHandlerList<Event>* pLists) {
    const u32 core = GetCoreIndex(s_CoreIndexSlot);
    return pLists[core < kJobEventCoreCount ? core : 0];
}

}  // namespace

void RenderPipelineListener::NotifyViewJob(u32 stage, RenderPipeline& pipeline, RmViewRecord& view, u32 index) {
    ViewJobEvent event;
    event.pPipeline = &pipeline;
    event.pView = &view;
    event.stage = stage;
    event.listenerId = id;
    event.index = index;
    GetCoreList(GetViewJobHandlers()).Tell(event);
}

void RenderPipelineListener::NotifyFrameJob(u32 stage, RenderPipeline& pipeline, s32 index) {
    FrameJobEvent event;
    event.pPipeline = &pipeline;
    event.stage = stage;
    event.listenerId = id;
    event.index = index;
    GetCoreList(GetFrameJobHandlers()).Tell(event);
}

void RenderPipeline::UpdateViews(RenderViewUpdateArg& arg) {
    // Job 0 is nobody's, the listener's jobs are 1..0x20
    s32 job = viewUpdateClaims++;
    while (job <= ViewUpdateJobCount) {
        if (job != 0 && pListener != nullptr) pListener->OnFrameJob(ViewUpdateStage, *this, job - 1);
        arg.jobCount += 1;
        job = viewUpdateClaims++;
        nn::os::YieldThread();
    }
    if (NN_UTIL_HAS_ANY(flags3b20, PipelineFlag3b20::UpdatesEnvObjects)) envObjects.UpdateActive();
}

}  // namespace gsys
