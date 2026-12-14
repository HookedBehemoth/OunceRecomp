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
    headKind = nn::util::HasAny(flags240, ModelGroupFlag240::PipelineGroup) ? ModelGroupHeadKind::Pipeline : ModelGroupHeadKind::One;
}

void ModelGroup::SetScene(const RenderPipeline* pScene) {
    if (pPipeline != nullptr && pPipeline != pScene) RemoveSceneGroup(*pPipeline, *this);
    pPipeline = pScene;
    OnGroupSceneSet(*this);
}

}  // namespace gsys
