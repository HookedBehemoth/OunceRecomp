// The entries of the views' and the environment's blocks (hr_host.h)
#include "agl/agl_DrawContext.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvObjects.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ScreenSpaceShadow.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_ShapeBlock.h"
#include "gsys/gsys_SkyAtmosphere.h"
#include "gsys/gsys_Ssao.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_Water.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_FrameTimer.h"
#include "gsys/gsys_View.h"
#include "gsys/gsys_ViewCreate.h"
#include "gsys/gsys_VolumeFog.h"
#include "gsys/gsys_WhiteBalance.h"
#include "hr_host.h"
#include "hr/stand_in.h"

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))

namespace {
const sead::Frustum& Frustum(const void* frustum) { return *static_cast<const sead::Frustum*>(frustum); }
const nn::util::Float3& Direction(const void* direction) { return *static_cast<const nn::util::Float3*>(direction); }
/// What an engine's pointer points to
template <typename T>
T* Load(const void* pAddress) { return *static_cast<T* const*>(pAddress); }

gsys::FrameTimerGlobals GetTimer() {
    const engine::Addresses& addresses = engine::GetAddresses();
    gsys::FrameTimerGlobals timer;
    timer.pTimer = Load<const gsys::FrameTimer>(addresses.pFrameTimer);
    timer.pThreadSystem = Load<const gsys::ThreadSystem>(addresses.pThreadSystem);
    timer.pThreadRegistry = Load<const gsys::ThreadRegistry>(addresses.pThreadRegistry);
    timer.coreSlot = {*static_cast<const u32*>(addresses.pCoreSlot)};
    return timer;
}
}  // namespace

SPINE_ENTRY void hr_host_spine_sun_occlusion_view(void* occlusion, uint32_t view, const void* frustum, const void* direction) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::SunOcclusion*>(occlusion)->UpdateView(view, Frustum(frustum), Direction(direction));
}
SPINE_ENTRY void hr_host_spine_item_camera(void* camera, uint32_t copy, const void* view, const void* projection) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::EnvItemCamera*>(camera)->Update(copy, *static_cast<const nn::util::MatrixRowMajor4x3f*>(view),
                                                      *static_cast<const nn::util::MatrixRowMajor4x4f*>(projection));
}
SPINE_ENTRY void hr_host_spine_cull_camera(void* camera, const void* frustum) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::GpuCullCamera*>(camera)->Update(Frustum(frustum), agl::GetGraphicsDepthMode());
}
SPINE_ENTRY void hr_host_spine_ssao_blur(void* ssao) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::Ssao*>(ssao)->UpdateBlur();
}
SPINE_ENTRY void hr_host_spine_grid_view(void* grid, uint32_t view, const void* frustum) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::EnvAf8*>(grid)->UpdateView(view, Frustum(frustum));
}
SPINE_ENTRY void hr_host_spine_ssao_view(void* ssao, const void* frustum, uint32_t view) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::Ssao*>(ssao)->UpdateView(Frustum(frustum), view);
}
SPINE_ENTRY void hr_host_spine_white_balance(void* balance) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::EnvWhiteBalance*>(balance)->Update();
}
SPINE_ENTRY void hr_host_spine_screen_space_shadow_view(void* shadow, const void* direction, const void* frustum) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::ScreenSpaceShadow*>(shadow)->UpdateView(Direction(direction), Frustum(frustum));
}
SPINE_ENTRY void hr_host_spine_shape_block(void* shapes) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::ShapeBlock*>(shapes)->Update();
}
SPINE_ENTRY void hr_host_spine_cluster_block(void* cluster) {
    const hr::TranslatedFrame frame;
    static_cast<agl::ViewFrustumCluster*>(cluster)->WriteBlock();
}
SPINE_ENTRY void hr_host_spine_water_volumes(void* volumes, uint32_t view, const void* frustum) {
    const hr::TranslatedFrame frame;
    gsys::BuildWaterVolumeViewList(*static_cast<gsys::WaterVolumeObject*>(volumes), view, Frustum(frustum));
}
SPINE_ENTRY void hr_host_spine_tone_curve(void* exposure, uint32_t view) {
    const hr::TranslatedFrame frame;
    gsys::UpdateToneCurve(*static_cast<gsys::EnvCa8View*>(exposure), view);
}
SPINE_ENTRY void hr_host_spine_entry_block(void* object, uint32_t view) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::EnvC10View*>(object)->Update(view);
}
SPINE_ENTRY void hr_host_spine_sky_block(float height, float near, float far, void* sky, uint32_t view) {
    const hr::TranslatedFrame frame;
    gsys::WriteSkyAtmosphereBlock(*static_cast<gsys::RmSkyGround*>(sky), view, height, near, far);
}
SPINE_ENTRY void hr_host_spine_sky_sizes(void* sky) {
    const hr::TranslatedFrame frame;
    gsys::WriteSkyDimsBlock(*static_cast<gsys::RmSkyGround*>(sky));
}
SPINE_ENTRY void hr_host_spine_volume_fog(void* fog, const void* scene, const void* view) {
    const hr::TranslatedFrame frame;
    const engine::Addresses& addresses = engine::GetAddresses();
    const gsys::FrameTimerGlobals timer = GetTimer();
    gsys::VolumeFogGlobals globals;
    globals.pPlayer = Load<const gsys::EnvPlayer>(addresses.pWorld);
    globals.pFrameTimer = &timer;
    globals.pVfxGsys = Load<const gsys::VfxGsysState>(addresses.pVfxGsys);
    globals.pModeSource = Load<const gsys::VolumeFogModeSource>(addresses.pFogModeSource);
    globals.pHistorySource = Load<const gsys::VolumeFogHistorySource>(addresses.pFogHistorySource);
    gsys::UpdateVolumeFog(*static_cast<gsys::EnvVolumeFog*>(fog), *static_cast<const gsys::RmModelScene*>(scene),
                          *static_cast<const gsys::EnvView*>(view), globals);
}
SPINE_ENTRY void hr_host_spine_scene_view(void* view, int32_t copy) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::RmViewRecord*>(view)->WriteSceneView(copy);
}
SPINE_ENTRY void hr_host_spine_view_pool(void* view, uint32_t index, const void* world_to_view, const void* projection, const void* frustum, uint32_t always,
                                        uint32_t cut) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::RmViewRecord*>(view)->WriteViewPool(index, *static_cast<const nn::util::MatrixRowMajor4x3f*>(world_to_view),
                                                          *static_cast<const nn::util::MatrixRowMajor4x4f*>(projection), Frustum(frustum),
                                                          (always & 1) != 0, (cut & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_projection_shadows(void* shadow) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::SunShadowModule*>(shadow)->UpdateFrame();
}
SPINE_ENTRY void hr_host_spine_local_shadow_begin(void* manager, void* pipeline, const void* sun) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::LocalShadowManager*>(manager)->BeginFrame(*static_cast<gsys::RenderPipeline*>(pipeline),
                                                                static_cast<const gsys::EnvLightState*>(sun));
}
SPINE_ENTRY void hr_host_spine_local_shadow_lights(void* lights, uint32_t view, void* manager) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::EnvBa0*>(lights)->WriteLights(view, *static_cast<gsys::LocalShadowManager*>(manager));
}
SPINE_ENTRY void hr_host_spine_effects_view(void* vfx, uint32_t view, const void* lights, const void* env_view) {
    const hr::TranslatedFrame frame;
    const engine::Addresses& addresses = engine::GetAddresses();
    const gsys::FrameTimerGlobals timer = GetTimer();
    gsys::EnvUpdateGlobals globals;
    globals.pFrameTimer = &timer;
    globals.pVfxManager = *static_cast<const gsys::VfxManager* const*>(addresses.pVfxManager);
    globals.pStageOwner = Load<const gsys::StageParamOwner>(addresses.pStageOwner);
    globals.pFlagTable = Load<const gsys::NamedFlagTable>(addresses.pNamedFlags);
    globals.pObject878 = Load<const gsys::WaterObject878>(addresses.pHeightMapFlags);
    globals.pReleaseQueue = Load<gsys::ResourceReleaseQueue>(addresses.pReleaseQueue);
    static_cast<gsys::VfxGsysState*>(vfx)->UpdateViewBlock(view, static_cast<const gsys::RmViewShadowWords*>(lights),
                                                           *static_cast<const gsys::EnvView*>(env_view), globals);
}
