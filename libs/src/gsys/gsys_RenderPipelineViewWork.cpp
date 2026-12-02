// The pipeline's view work (one thread's share of every view's work items and clocks)
#include <atomic>
#include <limits>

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

void RenderPipeline::BeginViews() {
    s32 lowest = std::numeric_limits<s32>::max();
    for (s32 k = 0; k < viewCount; ++k) {
        RmViewRecord& view = pViews[k];
        if ((view.flags54dc & RmViewRecord::Flag54dc_Phases) == 0) continue;
        viewMask |= 1u << (view.viewSlot & 31u);
        const EnvCasterRecord& record = *view.pCasterRecord;
        const s32 priority = (record.flags8e9 & EnvCasterRecord::Flag8e9_LowestPriority) != 0
                                 ? std::numeric_limits<s32>::min()
                                 : record.priority;
        if (priority < lowest) {
            primaryView = static_cast<s8>(view.viewSlot);
            lowest = priority;
        }
        for (s32 i = 0; i < workItemCount; ++i) ppWorkItems[i]->BeginView(view);
    }
    if (primaryView != -1) {
        const u32 index = static_cast<u32>(static_cast<s32>(primaryView));
        pViews[index < static_cast<u32>(viewCount) ? index : 0u].flags54dc |= RmViewRecord::Flag54dc_StaticDepthShadow;
    }
    gatherCount = static_cast<u8>(unk3208);
}

void RenderPipeline::RunViewWork() {
    for (s32 k = 0; k < viewCount; ++k) {
        RmViewRecord& view = pViews[k];
        if ((view.flags54dc & RmViewRecord::Flag54dc_Phases) == 0) continue;
        const u32 slot = view.viewSlot;
        std::atomic_ref<u32> claim(pClaims[claimLimit > slot ? slot : 0u].work);
        for (s32 index = static_cast<s32>(claim.fetch_add(1)); index < workItemCount + 2;
             index = static_cast<s32>(claim.fetch_add(1))) {
            if (index < workItemCount) {
                ppWorkItems[index]->RunView(view);
            } else if (index == workItemCount) {
                WriteViewClocks(view);
            } else if (pObject32f0 != nullptr) {
                FinishViewWork(view);
            }
            nn::os::YieldThread();
        }
    }
}

void RenderPipeline::WriteViewClocks(RmViewRecord& view) {
    const agl::UniformBlock& block = view.pCameras->viewBlock;
    const agl::UniformBlockMember* pMembers = block.GetLayout()->pMembers;
    auto* pPhases = reinterpret_cast<nn::util::Float4*>(block.GetCpuAddress() + pMembers[ViewBlockClockMember].offset);
    pPhases->x = clocks[0].time / clocks[0].period;
    pPhases->y = clocks[1].time / clocks[1].period;
    pPhases->z = clocks[2].time / clocks[2].period;
    pPhases->w = clocks[3].time / clocks[3].period;
    auto* pFrame = reinterpret_cast<u64*>(block.GetCpuAddress() + pMembers[ViewBlockFrameMember].offset);
    *pFrame = GetViewFrameCounter();
}

}  // namespace gsys
