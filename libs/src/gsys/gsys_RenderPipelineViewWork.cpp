// The pipeline's view work (one thread's share of every view's work items and clocks)
#include <limits>

#include "gsys/gsys_RenderPipeline.h"
#include "nn/os/os_Atomic.h"

namespace gsys {

void RenderPipeline::BeginViews() {
    s32 lowest = std::numeric_limits<s32>::max();
    for (s32 k = 0; k < viewCount; ++k) {
        RmViewRecord& view = pViews[k];
        if ((view.flags54dc & RmViewRecord::Flag54dc_Phases) == 0) continue;
        viewMask |= 1u << (view.viewSlot & 31u);
        const agl::lyr::Layer& record = *view.pCameraHolder;
        const s32 priority = NN_UTIL_HAS_ANY(record.layer3DFlags, agl::lyr::Layer3DFlag::LowestPriority)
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
    gatherCount = static_cast<u8>(cullViewCount);
}

void RenderPipeline::RunViewWork() {
    for (s32 k = 0; k < viewCount; ++k) {
        RmViewRecord& view = pViews[k];
        if ((view.flags54dc & RmViewRecord::Flag54dc_Phases) == 0) continue;
        const u32 slot = view.viewSlot;
        nn::os::AtomicRef<u32> claim(pClaims[claimLimit > slot ? slot : 0u].work);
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
