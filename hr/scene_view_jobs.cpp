#include "scene_view_jobs.h"

#include <cstdio>
#include <cstdlib>

#include "gsys/gsys_Env.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ViewSteps.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Water.h"

namespace gsys {

namespace {
/// Functions of the handler's other jobs that libs lacks: hr runs none of those jobs
[[noreturn]] void not_ported(const char* name) {
    std::fprintf(stderr, "hr: %s is not ported\n", name);
    std::abort();
}
}  // namespace

const SystemTextureSet& GetSystemTextures() { not_ported("GetSystemTextures"); }
const void* GetPrimitiveTexture(s32 index) {
    const void* pSlot = engine::GetAddresses().pSystemTextures;   // -> the set; its textures begin at +8
    if (pSlot == nullptr) not_ported("GetPrimitiveTexture");      // (hr's own drawing: there is no game)
    return (*static_cast<const void* const* const*>(pSlot))[1 + index];
}
const u32* GetViewSetupColors() { not_ported("GetViewSetupColors"); }
void LocalShadowManager::CollectCasterBox(RmViewRecord&) { not_ported("LocalShadowManager::CollectCasterBox"); }
void LocalShadowMap::UpdateCamera() { not_ported("LocalShadowMap::UpdateCamera"); }

}  // namespace gsys

namespace hr {

struct SceneViewJobs::Objects {
    gsys::RmScene scene;
    gsys::RenderPipeline pipeline;
    gsys::RmViewRecord view;
    gsys::RenderViewCamera camera;
};

SceneViewJobs::SceneViewJobs() : objects_(std::make_unique<Objects>()) {
    objects_->view.pCameras = &objects_->camera;
    objects_->view.cameraCount = 1;
}

SceneViewJobs::~SceneViewJobs() = default;

gsys::RmScene& SceneViewJobs::scene() { return objects_->scene; }
sead::Frustum& SceneViewJobs::frustum() { return objects_->camera.frustum; }
void SceneViewJobs::set_view(uint32_t index) { objects_->view.viewSlot = static_cast<u8>(index); }

void SceneViewJobs::run(gsys::ViewJob job) {
    gsys::ViewJobEvent event;
    event.pPipeline = &objects_->pipeline;
    event.pView = &objects_->view;
    event.listenerId = gsys::kMainSceneListener;
    event.index = job;
    gsys::RunSceneViewJob(objects_->scene, event);
}

}  // namespace hr
