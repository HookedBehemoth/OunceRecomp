// The entries of the views' and the environment's blocks (hr_host.h)
#include "agl/agl_DrawContext.h"
#include "agl/agl_OcclusionQuery.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvObjects.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ScreenSpaceShadow.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_SkyAtmosphere.h"
#include "gsys/gsys_Ssao.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_Water.h"
#include "engine/engine_Calls.h"
#include "game/game_WaterRipple.h"
#include "game_call.h"
#include "game_functions.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_Fluid.h"
#include "gsys/gsys_HeightMap.h"
#include "gsys/gsys_NamedCamera.h"
#include "gsys/gsys_PushQueues.h"
#include "sead/sead_Random.h"
#include "gsys/gsys_View.h"
#include "gsys/gsys_ViewCreate.h"
#include "gsys/gsys_VolumeFog.h"
#include "gsys/gsys_WhiteBalance.h"
#include "gsys/gsys_EnvLightGather.h"
#include "hr_host.h"

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))

namespace {
const sead::Frustum& Frustum(const void* frustum) { return *static_cast<const sead::Frustum*>(frustum); }
const nn::util::Float3& Direction(const void* direction) { return *static_cast<const nn::util::Float3*>(direction); }
}  // namespace

SPINE_ENTRY void hr_host_spine_cull_camera(void* camera, const void* frustum) {
    static_cast<gsys::GpuCullCamera*>(camera)->Update(Frustum(frustum), agl::GetGraphicsDepthMode());
}
SPINE_ENTRY void hr_host_spine_water_volumes(void* volumes, uint32_t view, const void* frustum) {
    gsys::BuildWaterVolumeViewList(*static_cast<gsys::WaterVolumeObject*>(volumes), view, Frustum(frustum));
}
SPINE_ENTRY void hr_host_spine_entry_block(void* object, uint32_t view) {
    static_cast<gsys::EnvC10View*>(object)->Update(view);
}
SPINE_ENTRY void hr_host_spine_env_light(void* scene, void* light) {
    static_cast<gsys::EnvLightScene*>(scene)->GatherLight(*static_cast<gsys::SceneLight*>(light));
}
SPINE_ENTRY void hr_host_spine_fluid(void* fluid, const void* scene, const void* view, void* random) {
    gsys::UpdateFluid(*static_cast<gsys::EnvFluid*>(fluid), *static_cast<const gsys::RmModelScene*>(scene),
                      *static_cast<const gsys::EnvView*>(view), static_cast<sead::Random*>(random));
}

namespace game {
f32 GetAtkFluidVelocityScale(const AtkRippleParam& param) {
    const f32* pScale = hrhost::guest::GetAtkRippleVelocityScale(param);
    return pScale != nullptr ? *pScale : 0.0f;
}
const void* GetDefaultBoxRadiusCode() { return reinterpret_cast<const void*>(f_phys_box_shape_default_radius); }
gsys::RmScene* GetCurrentScene() {
    const auto* pOwner = reinterpret_cast<const u8*>(g_scene_owner);
    return pOwner != nullptr ? *reinterpret_cast<gsys::RmScene* const*>(pOwner + 0x1e8) : nullptr;
}
}  // namespace game
