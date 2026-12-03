#include "gsys/gsys_SceneVfx.h"

#include "engine/engine_Calls.h"
#include "gsys/gsys_VfxDraw.h"

namespace gsys {

void DrawVfxSceneMethod(const RmViewRecord& view, agl::DrawHolder& holder, const RenderPassConfig& config, u32 method, JobContext* pJob) {
    constexpr u32 kVariation = 0;
    auto* pManager = *static_cast<VfxManager* const*>(engine::GetAddresses().pVfxManager);
    VfxManager::DrawSceneMethod(reinterpret_cast<const VfxDrawView&>(view), reinterpret_cast<VfxGfxContext*>(&holder),
                                reinterpret_cast<const VfxViewSet&>(config), method, kVariation, reinterpret_cast<VfxPassContext*>(pJob),
                                VfxViewKind::None, pManager, pManager);
}

}  // namespace gsys
