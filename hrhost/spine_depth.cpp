// The entries of the view's depths (hr_host.h)
#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_OcclusionQuery.h"
#include "gsys/gsys_CameraAlpha.h"
#include "gsys/gsys_DepthPasses.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_GBufferMerge.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_PipelineListener.h"
#include "gsys/gsys_SceneClear.h"
#include "gsys/gsys_SceneShadingAnalyzer.h"
#include "gsys/gsys_DecalAo.h"
#include "gsys/gsys_Reprojection.h"
#include "gsys/gsys_SkyTables.h"
#include "gsys/gsys_SceneDepth.h"
#include "gsys/gsys_ShadingRateImage.h"
#include "gsys/gsys_ViewClusters.h"
#include "gsys/gsys_ViewSteps.h"
#include "gsys/gsys_XluZPrePass.h"
#include "hr_host.h"
#include "hr/stand_in.h"

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))

namespace {
agl::DepthBufferDraw& Depth(void* buffer) { return *static_cast<agl::DepthBufferDraw*>(buffer); }
agl::DrawHolder& Holder(void* holder) { return *static_cast<agl::DrawHolder*>(holder); }
gsys::RenderPassConfig& Config(void* config) { return *static_cast<gsys::RenderPassConfig*>(config); }
}  // namespace

SPINE_ENTRY void hr_host_spine_linear_depths(void* config, void* holder, uint32_t view_slot) {
    const hr::TranslatedFrame frame;
    gsys::DrawLinearDepths(Config(config), Holder(holder), view_slot);
}
SPINE_ENTRY void hr_host_spine_reduced_depth(void* config, void* holder, uint32_t view_slot, uint32_t mask, uint32_t second, uint32_t quarter,
                                             uint32_t from_linear) {
    const hr::TranslatedFrame frame;
    gsys::DrawReducedDepth(Config(config), Holder(holder), view_slot, mask, (second & 1) != 0, (quarter & 1) != 0, (from_linear & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_depth_allocate_raw(void* buffer, void* holder, uint32_t level, uint32_t option) {
    const hr::TranslatedFrame frame;
    Depth(buffer).AllocateRaw(Holder(holder), level, (option & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_depth_allocate_linear(void* buffer, void* holder, uint32_t level) {
    const hr::TranslatedFrame frame;
    Depth(buffer).AllocateLinear(Holder(holder), level);
}
SPINE_ENTRY void hr_host_spine_depth_draw(void* buffer, void* holder, uint32_t level, uint32_t flags) {
    const hr::TranslatedFrame frame;
    Depth(buffer).Draw(Holder(holder), level, flags);
}
SPINE_ENTRY void hr_host_spine_depth_set_texture(void* buffer, uint32_t level, uint32_t kind, void* texture) {
    const hr::TranslatedFrame frame;
    Depth(buffer).SetTexture(level, kind, *static_cast<const agl::DynamicTexture*>(texture));
}
SPINE_ENTRY void hr_host_spine_depth_gather_grid(void* buffer, void* holder) {
    const hr::TranslatedFrame frame;
    Depth(buffer).GatherGrid(Holder(holder));
}
SPINE_ENTRY uint32_t hr_host_spine_depth_gather_is_translated(void* buffer) { return Depth(buffer).IsGatherTranslated() ? 1 : 0; }
SPINE_ENTRY void hr_host_spine_sun_occlusion_clear(void* occlusion, void* holder) {
    const hr::TranslatedFrame frame;
    static_cast<const gsys::SunOcclusion*>(occlusion)->Clear(Holder(holder));
}
SPINE_ENTRY void hr_host_spine_xlu_zprepass(void* groups, void* holder, void* view, uint32_t item_mask, uint32_t quiet, void* arg, uint32_t camera) {
    const hr::TranslatedFrame frame;
    const auto second = camera == 1 || camera == 2 ? static_cast<gsys::XluZPrePassCamera>(camera) : gsys::XluZPrePassCamera::First;
    gsys::DrawXluZPrePass(*static_cast<const gsys::XluZPrePassGroups*>(groups), Holder(holder), *static_cast<gsys::RmViewRecord*>(view), item_mask,
                          (quiet & 1) != 0, static_cast<gsys::PassInlineArg*>(arg), second);
}
SPINE_ENTRY void hr_host_spine_gbuffer_merge(void* format, void* holder) {
    const hr::TranslatedFrame frame;
    gsys::MergeGBuffer(*static_cast<gsys::RenderTargetFormat*>(format), Holder(holder));
}
SPINE_ENTRY void hr_host_spine_scene_clear(void* config, void* holder, void* view, const void* debug) {
    const hr::TranslatedFrame frame;
    gsys::ClearScene(Config(config), Holder(holder), *static_cast<gsys::RmViewRecord*>(view), static_cast<const gsys::ViewWorkEnd*>(debug));
}
SPINE_ENTRY void hr_host_spine_reprojection(void* views, void* holder, uint32_t view, void* depth) {
    const hr::TranslatedFrame frame;
    gsys::DrawReprojection(*static_cast<gsys::ColorCopyPass::SampledViews*>(views), Holder(holder), view, *static_cast<agl::DepthBufferDraw*>(depth));
}
SPINE_ENTRY void hr_host_spine_shading_rate_image(void* part, void* holder, void* view, const void* config, const void* texture_b,
                                                  const void* texture_d, uint32_t has_surface) {
    const hr::TranslatedFrame frame;
    gsys::DrawShadingRateImage(*static_cast<gsys::ColorCopyPass::OptionalPart*>(part), Holder(holder), *static_cast<gsys::RmViewRecord*>(view),
                               *static_cast<const gsys::RenderPassConfig*>(config), texture_b, texture_d, (has_surface & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_scene_depth_prepare(void* config, void* holder, uint32_t view, uint32_t options, const void* frustum) {
    const hr::TranslatedFrame frame;
    gsys::PrepareSceneDepth(Config(config), Holder(holder), view, options, *static_cast<const sead::Frustum*>(frustum));
}
SPINE_ENTRY void hr_host_spine_soft_edge_depth(void* config, void* holder, uint32_t view, uint32_t in_list, uint32_t moves_format) {
    const hr::TranslatedFrame frame;
    gsys::CopySoftEdgeDepth(Config(config), Holder(holder), view, (in_list & 1) != 0, (moves_format & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_depth_write_constants(void* buffer) {
    const hr::TranslatedFrame frame;
    Depth(buffer).WriteConstants();
}
SPINE_ENTRY void hr_host_spine_depth_read_grid(void* buffer) {
    const hr::TranslatedFrame frame;
    static_cast<agl::DepthBufferEx*>(buffer)->ReadDepthGrid();
}
SPINE_ENTRY void hr_host_spine_light_visibility_read(void* manager) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::LocalShadowManager*>(manager)->ReadLightVisibility();
}
SPINE_ENTRY void hr_host_spine_exposure_read(void* analyzer, uint32_t flags, const void* player) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::SceneShadingAnalyzer*>(analyzer)->Update(flags, *static_cast<const gsys::EnvPlayer*>(player));
}
SPINE_ENTRY void hr_host_spine_visibility_read(void* query) {
    const hr::TranslatedFrame frame;
    static_cast<agl::VisibilityQuery*>(query)->ReadResult();
}
SPINE_ENTRY void hr_host_spine_depth_work_read(void* buffer, uint32_t view) {
    const hr::TranslatedFrame frame;
    static_cast<agl::DepthBufferEx*>(buffer)->ReadDepthWork(view);
}
SPINE_ENTRY void hr_host_spine_foliage_lists_reset(void* objects) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::FoliageMeshObjects*>(objects)->ResetLists();
}
SPINE_ENTRY void hr_host_spine_foliage_scene_begin(void* scene, const void* system, void* random) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::FoliageScene*>(scene)->BeginFrame(*static_cast<const gsys::FoliageSystem*>(system), *static_cast<sead::Random*>(random));
}
SPINE_ENTRY void hr_host_spine_foliage_culling(void* context, void* holder, void* view) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::FoliageCullContext*>(context)->DispatchCulling(Holder(holder), *static_cast<gsys::RmViewRecord*>(view));
}
SPINE_ENTRY void hr_host_spine_foliage_mesh_placement(void* system, void* holder, void* view) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::FoliageSystem*>(system)->DispatchMeshPlacement(Holder(holder), *static_cast<gsys::RmViewRecord*>(view));
}
SPINE_ENTRY void hr_host_spine_foliage_shadow_impostors(void* system, void* holder, void* view) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::FoliageSystem*>(system)->DispatchShadowImpostors(Holder(holder), *static_cast<gsys::RmViewRecord*>(view));
}
SPINE_ENTRY void hr_host_spine_occlusion_depth(void* buffer, void* holder, const void*, const void* view) {
    const hr::TranslatedFrame frame;
    static_cast<agl::DepthBufferEx*>(buffer)->DrawOcclusionDepth(Holder(holder), gsys::GetOcclusionQueries(), *static_cast<const agl::OcclusionDepthView*>(view));
}
SPINE_ENTRY uint32_t hr_host_spine_occlusion_queries(void* set, void* holder, uint32_t view, uint32_t report) {
    const hr::TranslatedFrame frame;
    return static_cast<agl::OcclusionQuerySet*>(set)->Draw(Holder(holder), view, (report & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_pipeline_hook(void* hooks, uint32_t call, void* holder, int32_t point, void* pipeline, void* view) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::PipelineListener*>(hooks)->Send(static_cast<gsys::PipelineListener::Call>(call), Holder(holder), point,
                                                   *static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<gsys::RmViewRecord*>(view));
}
SPINE_ENTRY void hr_host_spine_camera_alpha(void* renderer, void* holder, uint32_t view) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::CameraAlphaRenderer*>(renderer)->Draw(Holder(holder), view);
}
SPINE_ENTRY void hr_host_spine_vegetation_compute(void* pass, const void* event) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::ColorCopyPass*>(pass)->Prepare(*static_cast<const gsys::ColorCopyEvent*>(event));
}
SPINE_ENTRY void hr_host_spine_sky_tables(void* sky, void* holder, uint32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawSkyTables(*static_cast<gsys::RmSkyGround*>(sky), Holder(holder), view);
}
SPINE_ENTRY void hr_host_spine_sampled_view(void* views, void* holder, uint32_t view, void* texture) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::ColorCopyPass::SampledViews*>(views)->DrawFirst(Holder(holder), view, *static_cast<agl::TextureSamplerData*>(texture));
}
SPINE_ENTRY void hr_host_spine_decal_ao(void* decals, void* holder) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::DecalAo*>(decals)->Draw(Holder(holder));
}
