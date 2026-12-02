// The pipeline's frame's first step
#include <atomic>

#include "agl/agl_CubeMap.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

void ListQueue(RenderPipeline& pipeline, RenderQueue& queue) {
    const s32 index = std::atomic_ref<s32>(pipeline.listCount).fetch_add(1);
    if (index < pipeline.listCapacity) pipeline.ppList[index] = &queue;
}

}  // namespace

void RenderPipeline::BeginFrame() {
    const bool hasQueueBuildA = (flags3b16 & Flag3b16_QueueBuildA) != 0 && (flags3b24 & Flag3b24_NoQueueBuildA) == 0;
    const bool hasQueueBuildB = (flags3b16 & Flag3b16_QueueBuildB) != 0 && (flags3b24 & Flag3b24_NoQueueBuildB) == 0;
    const bool hasBoth = (flags3b18 & Flag3b18_TwoCopies) != 0 && (flags3b18 & Flag3b18_Unk7) != 0;
    u16 buildFlags = 0;
    if (hasQueueBuildA) buildFlags |= QueueBuildFlag_A;
    if (hasQueueBuildB) buildFlags |= QueueBuildFlag_B;
    if (!hasBoth) buildFlags |= QueueBuildFlag_Unk7;
    BeginQueueBuild(buildFlags);
    if (pListener != nullptr) pListener->OnFrameEvent(RenderPipelineListener::Event_FrameBegin, *this);

    if ((flags3b18 & Flag3b18_TwoCopies) != 0) {
        blockCopy = static_cast<u8>(1 - blockCopy);
        envObjects.state &= ~EnvObjectSet::State_KeepCount;
    } else {
        envObjects.state |= EnvObjectSet::State_KeepCount;
    }
    if (pEnvObjectBlock != nullptr) pEnvObjectBlock->SetCurrentCopy(blockCopy);
    if (pEnvObjectDataBlock != nullptr) pEnvObjectDataBlock->SetCurrentCopy(blockCopy);
    frame = GetFrameCounter() + 1;
    PollEnvFiles();

    if (pProbes != nullptr && pProbeOptions->probeJobs == 1) {
        pProbes->SetupFrame(agl::env::GetCubeFrameConstants());
        for (RenderQueue& queue : pProbes->queues) ListQueue(*this, queue);
    }
    if (pObject3108 != nullptr && pProbeOptions->object3108Update == 1 && BeginObject3108Frame(pObject3108)) {
        UpdateProbePart();
    }

    const FrameOverride* pOverride = pFrameOverride;
    if (pOverride != nullptr) {
        const bool isOn = (pOverride->flags & FrameOverride::Flag_On) != 0 && pOptions->frameOverride == 1;
        const bool isBlocked = pObject32f0 != nullptr && (pObject32f0->flags & ViewWorkEnd::Flag_NoFrameOverride) != 0;
        if (!isOn || isBlocked) pOverride = nullptr;
    }
    BeginPostFrame(pOverride);
    viewMask = 0;
    primaryView = -1;
    flags3b1c |= Flag3b1c_Began;
}

}  // namespace gsys
