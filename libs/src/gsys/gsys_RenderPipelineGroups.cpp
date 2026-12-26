// The pipeline's model groups: their updates and the cull of their visible models, shared by the calc threads

#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/os/os_Atomic.h"
#include "sead/sead_PtrArray.h"

namespace gsys {

void RenderPipeline::SortGroups() {
    if (!NN_UTIL_HAS_ANY(flags3200, PipelineCullFlag::SortGroups)) return;
    const ModelGroupList& list = groupLists[nn::util::ToUnderlying(ModelGroupHeadKind::Several)];
    sead::HeapSort(list.ppGroups, list.count,
                   [](const ModelGroup* pA, const ModelGroup* pB) { return pB->headCount <=> pA->headCount; });
}

void RenderPipeline::SortVisibleHeads() {
    if (!NN_UTIL_HAS_ANY(flags3200, PipelineCullFlag::SortVisibleHeads)) return;
    sead::HeapSort(ppVisibleHeads, visibleHeadCount, [](const ModelGroupNode* pA, const ModelGroupNode* pB) {
        return static_cast<s32>(pB->pUnit->drawItemCount - pA->pUnit->drawItemCount);
    });
}

void RenderPipeline::CullVisible(ModelGroupNode& first, s32 core) {
    const RenderPipeline& config = *pConfigPipeline;
    first.flags &= ~ModelGroupNodeFlag::Listed;
    for (ModelGroupNode* pNode = &first; pNode != nullptr; pNode = pNode->pNextVisible) {
        ModelUnit& unit = *pNode->pUnit;
        if (static_cast<s32>(pNode->callbacks.size()) > 0) {
            for (ModelCullCallback* pCallback : pNode->callbacks) {
                pCallback->OnCull(config.envObjects.lodScale, unit, config.viewMask);
            }
        }
        CullModel(unit, nn::util::ToUnderlying(queueBuildFlags), pQueueSets, gatherCount, config, core);
    }
}

void RenderPipeline::CullGroups(RenderViewUpdateArg& arg) {
    const ModelGroupList& list = groupLists[nn::util::ToUnderlying(ModelGroupHeadKind::Pipeline)];
    const s32 count = list.count;
    s32 claim = nn::os::AtomicRef<s32>(sharedGroupClaims).fetch_add(1);
    if (claim != 0 || count != 0) {
        for (; claim < count; claim = nn::os::AtomicRef<s32>(sharedGroupClaims).fetch_add(1)) {
            ModelGroup& group = *list.ppGroups[claim];
            if (group.UpdateFrame()) {
                u32 order = 0;
                for (s32 i = 0; i < group.headCount; ++i) {
                    ModelGroupNode* pFirst =
                        group.LinkVisible(i, pConfigPipeline->viewMask, pConfigPipeline->layerMask, order);
                    if (pFirst != nullptr) CullVisible(*pFirst, static_cast<s32>(arg.coreIndex));
                }
            }
            ++arg.jobCount;
        }
        const s32 done = static_cast<s32>(arg.jobCount);
        if (done < 1) return;
        if (nn::os::AtomicRef<s32>(sharedGroupsDone).fetch_add(done) != count - done) return;
    }
    arg.unk08 = 1;
}

bool RenderPipeline::ListVisibleHeads() {
    const ModelGroupList& list = groupLists[nn::util::ToUnderlying(ModelGroupHeadKind::Several)];
    const s32 count = list.count;
    s32 claim = nn::os::AtomicRef<s32>(groupClaims).fetch_add(1);
    if (claim != 0 || count != 0) {
        if (claim >= count) return false;
        s32 done = 0;
        for (; claim < count; claim = nn::os::AtomicRef<s32>(groupClaims).fetch_add(1)) {
            ModelGroup& group = *list.ppGroups[claim];
            const s32 headCount = group.headCount;
            if (group.UpdateFrame() && headCount > 0 && visibleHeadCount + headCount < visibleHeadCapacity) {
                u32 order = 0;
                for (s32 i = 0; i < headCount; ++i) {
                    ModelGroupNode* pFirst =
                        group.LinkVisible(i, pConfigPipeline->viewMask, pConfigPipeline->layerMask, order);
                    if (pFirst == nullptr) continue;
                    pFirst->flags |= ModelGroupNodeFlag::Listed;
                    const s32 index = nn::os::AtomicRef<s32>(visibleHeadCount).fetch_add(1);
                    if (index < visibleHeadCapacity) ppVisibleHeads[index] = pFirst;
                }
            }
            ++done;
        }
        if (nn::os::AtomicRef<s32>(groupsDone).fetch_add(done) != count - done) return false;
    }
    SortVisibleHeads();
    return true;
}

void RenderPipeline::CullVisibleHeads(s32 core) {
    const s32 count = visibleHeadCount;
    s32 claim = nn::os::AtomicRef<s32>(visibleHeadClaims).fetch_add(1);
    if (claim >= count) return;
    s32 done = 0;
    for (; claim < count; claim = nn::os::AtomicRef<s32>(visibleHeadClaims).fetch_add(1)) {
        CullVisible(*ppVisibleHeads[claim], core);
        ++done;
    }
    nn::os::AtomicRef<s32>(visibleHeadsDone).fetch_add(done);
}

void RenderPipeline::CullSingleGroups(s32 core) {
    const ModelGroupList& list = groupLists[nn::util::ToUnderlying(ModelGroupHeadKind::One)];
    const s32 count = list.count;
    s32 claim = nn::os::AtomicRef<s32>(singleGroupClaims).fetch_add(1);
    if (claim >= count) return;
    s32 done = 0;
    for (; claim < count; claim = nn::os::AtomicRef<s32>(singleGroupClaims).fetch_add(1)) {
        ModelGroup& group = *list.ppGroups[claim];
        if (group.UpdateFrame()) {
            u32 order = 0;
            ModelGroupNode* pFirst = group.LinkVisible(0, pConfigPipeline->viewMask, pConfigPipeline->layerMask, order);
            if (pFirst != nullptr) CullVisible(*pFirst, core);
        }
        ++done;
    }
    nn::os::AtomicRef<s32>(singleGroupsDone).fetch_add(done);
}

}  // namespace gsys
