#include <cstring>

#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

void UpdateShadowBoxes(RmShadowBoxList* pShadowBoxes, RmModelScene* pModelScene, EnvView* pView) {
    // (one object each: the model scene is the render pipeline, the view's state its record queue)
    RenderPipeline& pipeline = *reinterpret_cast<RenderPipeline*>(pModelScene);
    RenderQueue* pQueue = reinterpret_cast<RenderQueue*>(const_cast<EnvViewState*>(pView->pState));
    const RenderPassConfig& config = *pipeline.pPassConfig;
    const RenderPassConfigEntry& entry = config.GetEntry(pView->index);
    pShadowBoxes->width = ConvertToU32Saturated(entry.scissorC[2] - entry.scissorC[0]);
    pShadowBoxes->height = ConvertToU32Saturated(entry.scissorC[3] - entry.scissorC[1]);

    for (u32 i = 0; i < RmShadowBoxList::KeyCount; ++i) {
        RenderPassKey& key = pShadowBoxes->pKeys[i < pShadowBoxes->keyCount ? i : 0];
        for (s32 j = 0; j < 4; ++j) key.scissor[j] = entry.scissorC[j];
        key.viewport.bounds = entry.viewportC.bounds;
        for (u8& channel : key.channels) channel = 0;
        key.channels[0] = static_cast<u8>(config.reducedChannelByte);
        key.channels[8] = static_cast<u8>(config.reducedQuatChannelByte8);
        pipeline.CutQueueJobs(pView, pQueue, &key);
    }
}

void RmShadowBoxList::AddBox(const RmShadowBox& box) {
    if (RmShadowBox* pRecord = AllocBox()) *pRecord = box;
}

void RmShadowBoxList::FreeBox(RmShadowBox& box) {
    nn::os::LockMutex(&mutex);
    box.OnFreed();
    for (s32 i = 0; i < usedCount; ++i) {
        if (ppUsed[i] != &box) continue;
        usedCount -= 1;
        std::memmove(ppUsed + i, ppUsed + i + 1, static_cast<size_t>(usedCount - i) * sizeof(RmShadowBox*));
        free.pushBack(&box);
        break;
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
