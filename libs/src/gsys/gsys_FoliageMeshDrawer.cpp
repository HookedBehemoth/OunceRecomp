// The foliage mesh drawers' shared draw gate
#include "gsys/gsys_Foliage.h"

namespace gsys {

void FoliageMeshDrawer::DrawShape(const MeshDrawRecord& record, const JobShapeResource* pShape) const {
    if ((flags & FoliageMeshDrawerFlag::Ready) != FoliageMeshDrawerFlag::Ready) return;
    if (!IsDrawable()) return;

    const FoliageSystem& system = GetFoliageSystem();
    if ((system.ctxArg.dispatchOff & 1u) != 0) return;
    if ((system.flags & FoliageSystemFlag::MeshDrawsOff) != 0) return;
    const FoliageScene& scene = *system.pCullContext->pScene;
    if ((__atomic_load_n(&scene.state, __ATOMIC_ACQUIRE) & FoliageSceneState::Ready) == 0) return;

    const u8 slot = record.pContext->viewSlot;
    if (pCullContext->drawViewCount <= slot) return;
    const FoliageDrawView& view = pCullContext->pDrawViews[slot];
    if (view.enabled != 1 || view.viewIndex < 0) return;
    if (pShape != pSettings->pShape) return;
    Draw(record, static_cast<u32>(view.viewIndex));
}

}  // namespace gsys
