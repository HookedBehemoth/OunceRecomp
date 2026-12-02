// The translated frame's entry points (docs/graphics/seam/frame-spine.md)
#include "hr_host.h"
#include "hr/stand_in.h"
#include "spine_calls.h"

#include "agl/agl_Layer.h"
#include "agl/agl_LayerList.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_FrameRecording.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Layer3D.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_RenderJob.h"
#include "nvn/nvn_Procs.h"

extern "C" __attribute__((visibility("default"))) void hr_host_spine_setup(const spine_nvn* procs, const spine_calls* calls, const spine_addresses* addresses) {
    nvn::SetProcs(*procs);
    engine::SetUp(hrhost::counted_calls(*calls), *addresses);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_list_record_post(void* display, void* layer, int32_t sort_key) {
    const hr::TranslatedFrame frame;
    agl::lyr::Layer::Record(*static_cast<agl::lyr::LayerDisplay*>(display), *static_cast<agl::lyr::Layer*>(layer), sort_key);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_item_step(void* layer, void* step) {
    const hr::TranslatedFrame frame;
    static_cast<agl::lyr::Layer*>(layer)->DrawStep(*static_cast<agl::lyr::LayerStep*>(step));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_step_kind0(void* pipeline, void* step, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawLayer3DSetup(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_step_kind1(void* pipeline, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::WriteLayer3DCamera(*static_cast<gsys::RenderPipeline*>(pipeline), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_lists_call(void* holder, const void* lists, int32_t count) {
    const hr::TranslatedFrame frame;
    agl::lyr::CallLayerLists(*static_cast<agl::JobHolder*>(holder), static_cast<const agl::lyr::LayerList* const*>(lists), count);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_decals_static_shadow(void* pipeline, void* step, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawLayer3DDecalsStaticShadow(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_pass_opaque_xlu(void* pipeline, void* step, int32_t view) {
    const hr::TranslatedFrame frame;
    gsys::DrawLayer3DOpaqueXlu(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_record_frame(uint32_t parts) {
    const hr::TranslatedFrame frame;
    gsys::RecordFrame(parts);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_job_run(void* job) {
    const hr::TranslatedFrame frame;
    static_cast<gsys::LayerJob*>(job)->Run();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_render_job(void* queue, void* holder, void* pool, const void* key, void* pass,
                                                                               const void* range, void* inline_arg) {
    gsys::RecordRenderJob(*static_cast<gsys::RenderQueue*>(queue), *static_cast<gsys::RecordingHolder*>(holder),
                          *static_cast<gsys::RenderCommandPool*>(pool), *static_cast<const gsys::RenderPassKey*>(key),
                          *static_cast<gsys::JobPass*>(pass), *static_cast<const gsys::RenderJobRange*>(range),
                          static_cast<gsys::PassInlineArg*>(inline_arg));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_pass_inline(void* queue, void* holder, const void* key, void* pass,
                                                                                const void* range, uint32_t flags, void* out, void* inline_arg) {
    gsys::RecordPassInline(*static_cast<gsys::RenderQueue*>(queue), *static_cast<gsys::RecordingHolder*>(holder),
                           *static_cast<const gsys::RenderPassKey*>(key), *static_cast<gsys::JobPass*>(pass),
                           *static_cast<const gsys::RenderJobRange*>(range), flags, static_cast<u32*>(out),
                           static_cast<gsys::PassInlineArg*>(inline_arg));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_material_bind(void* context, const void* item) {
    return gsys::BindMaterial(*static_cast<gsys::JobContext*>(context), *static_cast<const gsys::SetupShapeItem*>(item));
}
