// The pipeline's frame's first step

#include "agl/agl_CubeMap.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

void RenderPipeline::BeginFrame() {
    const bool hasViewTests =
        NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::ViewTests) && !NN_UTIL_HAS_ANY(flags3b24, PipelineFlag3b24::NoViewTests);
    const bool hasOccluder =
        NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::Occluder) && !NN_UTIL_HAS_ANY(flags3b24, PipelineFlag3b24::NoOccluder);
    const bool hasBoth = NN_UTIL_HAS_ANY(flags3b18, PipelineFlag3b18::TwoCopies) && NN_UTIL_HAS_ANY(flags3b18, PipelineFlag3b18::Unk7);
    QueueBuildFlag buildFlags = QueueBuildFlag::None;
    if (hasViewTests) buildFlags = buildFlags | QueueBuildFlag::ViewTests;
    if (hasOccluder) buildFlags = buildFlags | QueueBuildFlag::Occluder;
    if (!hasBoth) buildFlags = buildFlags | QueueBuildFlag::CycleStep;
    BeginQueueBuild(buildFlags);
    if (pListener != nullptr) pListener->OnFrameEvent(RenderPipelineListener::Event_FrameBegin, *this);

    if (NN_UTIL_HAS_ANY(flags3b18, PipelineFlag3b18::TwoCopies)) {
        blockCopy = static_cast<u8>(1 - blockCopy);
        envObjects.state = envObjects.state & ~EnvObjectSetState::KeepCount;
    } else {
        envObjects.state = envObjects.state | EnvObjectSetState::KeepCount;
    }
    if (pEnvObjectBlock != nullptr) pEnvObjectBlock->SetCurrentCopy(blockCopy);
    if (pEnvObjectDataBlock != nullptr) pEnvObjectDataBlock->SetCurrentCopy(blockCopy);
    frame = GetFrameCounter() + 1;
    PollEnvFiles();

    if (pProbes != nullptr && pProbeOptions->envCubeMap == 1) {
        pProbes->SetupFrame(agl::env::GetCubeFrameConstants());
        for (RenderQueue& queue : pProbes->queues) ListQueue(queue);
    }
    if (pLightMap != nullptr && pProbeOptions->lightMap == 1 && BeginObject3108Frame(pLightMap)) {
        UpdateProbePart();
    }

    const FrameOverride* pOverride = pFrameOverride;
    if (pOverride != nullptr) {
        const bool isOn = NN_UTIL_HAS_ANY(pOverride->flags, FrameOverrideFlag::On) && pOptions->gpuStressAnalyzerEnable == 1;
        const bool isBlocked = pObject32f0 != nullptr && NN_UTIL_HAS_ANY(pObject32f0->flags, ViewWorkEndFlag::Visualize);
        if (!isOn || isBlocked) pOverride = nullptr;
    }
    BeginPostFrame(pOverride);
    viewMask = 0;
    primaryView = -1;
    flags3b1c = flags3b1c | PipelineFlag3b1c::Began;
}

}  // namespace gsys
