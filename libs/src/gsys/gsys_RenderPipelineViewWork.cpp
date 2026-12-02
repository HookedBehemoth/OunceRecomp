// The pipeline's view work (one thread's share of every view's work items and clocks)
#include <atomic>

#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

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
