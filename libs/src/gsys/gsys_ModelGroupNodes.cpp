// A group's models: taken out, a scene set
#include "gsys/gsys_ModelGroup.h"

namespace gsys {

void ModelGroup::Clear() {
    const u32 count = GetUpdatedNodeCount();
    for (u32 i = 0; i < count; ++i) {
        ModelGroupNode& node = pNodes[i];
        node.pUnit->OnRemoved();
        node.callbacks.clear();
    }
    nodeLimit = 0;
    headCount = 0;
    preparedCount = 0;
    unk24a = (flags240 & Flag240_Unk6) != 0 ? 2 : 0;
}

void ModelGroup::SetScene(const RenderPipeline* pScene) {
    if (pPipeline != nullptr && pPipeline != pScene) RemoveSceneGroup(*pPipeline, *this);
    pPipeline = pScene;
    OnGroupSceneSet(*this);
}

}  // namespace gsys
