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

#define SPINE_ENTRY extern "C" __attribute__((visibility("default")))

namespace {
agl::DepthBufferDraw& Depth(void* buffer) { return *static_cast<agl::DepthBufferDraw*>(buffer); }
agl::DrawHolder& Holder(void* holder) { return *static_cast<agl::DrawHolder*>(holder); }
gsys::RenderPassConfig& Config(void* config) { return *static_cast<gsys::RenderPassConfig*>(config); }
}  // namespace

SPINE_ENTRY void hr_host_spine_linear_depths(void* config, void* holder, uint32_t view_slot) {
    gsys::DrawLinearDepths(Config(config), Holder(holder), view_slot);
}
SPINE_ENTRY void hr_host_spine_reduced_depth(void* config, void* holder, uint32_t view_slot, uint32_t mask, uint32_t second, uint32_t quarter,
                                             uint32_t from_linear) {
    gsys::DrawReducedDepth(Config(config), Holder(holder), view_slot, mask, (second & 1) != 0, (quarter & 1) != 0, (from_linear & 1) != 0);
}
SPINE_ENTRY void hr_host_spine_depth_allocate_linear(void* buffer, void* holder, uint32_t level) {
    Depth(buffer).AllocateLinear(Holder(holder), level);
}
SPINE_ENTRY void hr_host_spine_depth_draw(void* buffer, void* holder, uint32_t level, uint32_t flags) {
    Depth(buffer).Draw(Holder(holder), level, flags);
}
SPINE_ENTRY void hr_host_spine_xlu_zprepass(void* groups, void* holder, void* view, uint32_t item_mask, uint32_t quiet, void* arg, uint32_t camera) {
    const auto second = camera == 1 || camera == 2 ? static_cast<gsys::XluZPrePassCamera>(camera) : gsys::XluZPrePassCamera::First;
    gsys::DrawXluZPrePass(*static_cast<const gsys::XluZPrePassGroups*>(groups), Holder(holder), *static_cast<gsys::RmViewRecord*>(view), item_mask,
                          (quiet & 1) != 0, static_cast<gsys::PassInlineArg*>(arg), second);
}
SPINE_ENTRY void hr_host_spine_depth_read_grid(void* buffer) {
    static_cast<agl::DepthBufferEx*>(buffer)->ReadDepthGrid();
}
SPINE_ENTRY void hr_host_spine_light_visibility_read(void* manager) {
    static_cast<gsys::LocalShadowManager*>(manager)->ReadLightVisibility();
}
SPINE_ENTRY void hr_host_spine_exposure_read(void* analyzer, uint32_t flags, const void* player) {
    static_cast<gsys::SceneShadingAnalyzer*>(analyzer)->Update(flags, *static_cast<const gsys::EnvPlayer*>(player));
}
SPINE_ENTRY void hr_host_spine_visibility_read(void* query) {
    static_cast<agl::VisibilityQuery*>(query)->ReadResult();
}
SPINE_ENTRY void hr_host_spine_depth_work_read(void* buffer, uint32_t view) {
    static_cast<agl::DepthBufferEx*>(buffer)->ReadDepthWork(view);
}
SPINE_ENTRY uint32_t hr_host_spine_occlusion_queries(void* set, void* holder, uint32_t view, uint32_t report) {
    return static_cast<agl::OcclusionQuerySet*>(set)->Draw(Holder(holder), view, (report & 1) != 0);
}
