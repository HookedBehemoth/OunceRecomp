#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_ModelViews.h"
#include "nn/util/util_Memory.h"

namespace gsys {

void FoliageCullContext::BeginFrame(const FoliageSystem& system, const FrameTimer& timer, sead::Random& random,
                                    const ModelView* pCullViews, s32 cullViewCount) {
    nn::util::CopyMemory(&ctxArg, &system.ctxArg, FoliageCtxArgSize);

    const bool wasOff = (flags & FoliageCullFlag::OcclusionOffNow) != 0;
    flags &= ~(FoliageCullFlag::OcclusionOffNow | FoliageCullFlag::OcclusionOffLast);
    if (wasOff) flags |= FoliageCullFlag::OcclusionOffLast;
    if ((flags & FoliageCullFlag::OcclusionOffNext) != 0) {
        flags &= ~FoliageCullFlag::OcclusionOffNext;
        flags |= FoliageCullFlag::OcclusionOffNow;
    }
    stepRate = timer.unk10;
    frameCount++;
    if (frameCount == 0xffffffffu) frameCount = 0;

    pScene->BeginFrame(system, random);
    pMeshObjects->ResetLists();
    for (u32 i = 0; i < viewCount; i++) {
        FoliageCullView& view = pViews[i];
        if (view.cullViewId < 0) continue;
        for (s32 j = 0; j < cullViewCount; j++) {
            if (view.cullViewId != pCullViews[j].viewIndex) continue;
            UpdateCtxBlocks(view, ctxArg);
            break;
        }
    }

    FoliageGatherQuery* pQuery = gatherQueriesTaken.Pop();
    if (pQuery != nullptr) pQuery->ReadBack();
}

}  // namespace gsys
