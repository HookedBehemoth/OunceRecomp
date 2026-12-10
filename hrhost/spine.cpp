// The translated frame's entry points (docs/graphics/seam/frame-spine.md)
#include <bit>
#include "agl/agl_JobWork.h"
#include "hr_host.h"
#include "spine_calls.h"

#include "agl/agl_Layer.h"
#include "agl/agl_LayerList.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "gsys/gsys_VfxDraw.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxModuleFactory.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_ResourceFile.h"
#include "nn/vfx/vfx_Renderer.h"
#include "gsys/gsys_BeforeWater.h"
#include "gsys/gsys_SurfaceVfx.h"
#include "gsys/gsys_DeferredLighting.h"
#include "gsys/gsys_LensFlare.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SkinShading.h"
#include "gsys/gsys_Reflection.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_WetMask.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_FrameRecording.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Layer3D.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_ResolutionControl.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_RenderJob.h"
#include "agl/agl_MainScreen.h"
#include "agl/agl_WindowBlit.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_CubeFaceDraw.h"
#include "gsys/gsys_GpuCull.h"
#include "gsys/gsys_SceneColor.h"
#include "gsys/gsys_Stars.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_VfxSystemBind.h"
#include "gsys/gsys_Smaa.h"
#include "gsys/gsys_ToneMapping.h"
#include "nvn/nvn_Procs.h"
#include "tera/tera_GroundDraw.h"
#include "tera/tera_GroundSelect.h"
#include "tera/tera_NormalMap.h"
#include "ui2d/ui2d_Effects.h"
#include "ui2d/ui2d_GlyphTexture.h"
#include "ui2d/ui2d_LayerDraw.h"
#include "ui2d/ui2d_Picture.h"
#include "ui2d/ui2d_TextBox.h"

extern "C" __attribute__((visibility("default"))) void hr_host_spine_setup(const spine_addresses* addresses) {
    engine::addresses = *addresses;
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_record_frame(uint32_t parts) {
    gsys::RecordFrame(parts);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_render_job(void* queue, void* holder, void* pool, const void* key, void* pass,
                                                                               const void* range, void* inline_arg) {
    gsys::RecordRenderJob(*static_cast<gsys::RenderQueue*>(queue), *static_cast<agl::DrawHolder*>(holder),
                          *static_cast<agl::lyr::ListRecorder*>(pool), *static_cast<const gsys::RenderPassKey*>(key),
                          *static_cast<gsys::JobPass*>(pass), *static_cast<const gsys::RenderJobRange*>(range),
                          static_cast<gsys::PassInlineArg*>(inline_arg));
}
extern "C" __attribute__((visibility("default"))) uint64_t hr_host_spine_resolution_update(void* resolution, const void* frame) {
    const gsys::ResolutionChoice choice =
        static_cast<gsys::ResolutionControl*>(resolution)->Update(*static_cast<const gsys::ResolutionFrame*>(frame));
    return static_cast<uint64_t>(choice.state) << 32 | std::bit_cast<uint32_t>(choice.scale);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_display_update(void* settings, void* target) {
    static_cast<gsys::DisplaySettings*>(settings)->Update(target);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_scene_update(void* scene, uint32_t paused) {
    gsys::UpdateScene(*static_cast<gsys::RmScene*>(scene), (paused & 1) != 0);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_sun_shadow_quality_init(void* quality, void* context, void* heap) {
    static_cast<gsys::SunShadowQuality*>(quality)->Init(*static_cast<gsys::ShadowCalcContext*>(context), heap);
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_material_bind(void* context, const void* item) {
    return gsys::BindMaterial(*static_cast<gsys::JobContext*>(context), *static_cast<const gsys::SetupShapeItem*>(item));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_item_invoke(void* delegate, void* step) {
    auto* pItem = reinterpret_cast<agl::lyr::LayerItem*>(static_cast<u8*>(delegate) - offsetof(agl::lyr::LayerItem, pCallTable));
    pItem->Draw(*static_cast<agl::lyr::LayerStep*>(step));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_env_block_write(void* pass, int32_t index) {
    static_cast<gsys::RmViewRecord*>(pass)->WriteEnvBlock(index);
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_vfx_renderer_setup(void* renderer, void* command, void* info) {
    return static_cast<nn::vfx::Renderer*>(renderer)->SetupDraw(static_cast<nn::gfx::CommandBuffer*>(command),
                                                                     *static_cast<nn::vfx::RenderInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_constants_memory(void* memory, void* heap, const void* sizes) {
    static_cast<ui2d::ConstantMemory*>(memory)->Init(heap, *static_cast<const ui2d::ConstantMemory::Sizes*>(sizes));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_constants_swap(void* memory) { static_cast<ui2d::ConstantMemory*>(memory)->Swap(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_glyphs_plot(void* texture, const void* picture, void* place, int missing, const void* style, const void* sizes, int character) {
    static_cast<ui2d::GlyphTexture*>(texture)->Plot(*static_cast<const ui2d::GlyphPicture*>(picture), *static_cast<ui2d::GlyphPlace*>(place),
                                                    missing != 0, *static_cast<const ui2d::GlyphStyle*>(style),
                                                    *static_cast<const ui2d::CharacterSizes*>(sizes), character);
}
extern "C" __attribute__((visibility("default"))) int hr_host_spine_ui_glyphs_end_plots(void* texture) {
    return static_cast<ui2d::GlyphTexture*>(texture)->EndPlots() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_terrain_select(void* stage, void* scene, void* context, uint32_t stage_index,
                                                                                        uint32_t frame_parity) {
    return tera::GroundSelect(static_cast<tera::GroundStage*>(stage), static_cast<tera::Scene*>(scene), static_cast<tera::ViewContext*>(context), stage_index, frame_parity);
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_terrain_view_frame_lock(void* scene) {
    auto& s = *static_cast<tera::Scene*>(scene);
    return s.HasViewBlocks() && s.view_block_writer == nullptr ? &s.views_lock : nullptr;
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_terrain_view_frame(void* scene, uint32_t view) {
    static_cast<tera::Scene*>(scene)->WriteViewBlock(view);
}
extern "C" __attribute__((visibility("default"))) int hr_host_spine_terrain_view_update(float range_scale, void* view, void* scene, const void* eye) {
    auto& v = *static_cast<tera::DrawView*>(view);
    if (!v.IsAllGround()) return -1;
    return v.Update(range_scale, *static_cast<tera::Scene*>(scene), static_cast<const f32*>(eye));
}
extern "C" __attribute__((visibility("default"))) int hr_host_spine_terrain_view_block(void* scene, uint32_t view, uint32_t all_copies) {
    auto& s = *static_cast<tera::Scene*>(scene);
    if (s.view_block_writer != nullptr) return 0;
    s.ViewRefresh(view, (all_copies & 1) != 0);
    return 1;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_terrain_normal_map(const void* maker, void* holder, const void* target,
                                                                                            const void* resources) {
    return static_cast<const tera::NormalMapResource*>(maker)->Draw(*static_cast<agl::DrawHolder*>(holder), *static_cast<const agl::TextureData*>(target),
                                                                    static_cast<const tera::Resource* const*>(resources));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_terrain_draw(void* drawable, uint32_t view, const void* args) {
    static_cast<tera::Drawable*>(drawable)->DrawShape(view, *static_cast<const tera::DrawArgs*>(args));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_reflection_channels(const void* reflection, void* channels) {
    *static_cast<gsys::ReflectionChannels*>(channels) = static_cast<const gsys::Reflection*>(reflection)->GetChannels();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_shadow_bias(void* shadows, const void* draw) {
    static_cast<gsys::LocalShadowManager*>(shadows)->DrawBiasPerShape(*static_cast<const gsys::PassShapeDraw*>(draw));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_cube_face(void* scene, const void* event) {
    static_cast<gsys::ColorCopyPass*>(scene)->DrawCubeFace(*static_cast<const gsys::CubeFaceDrawEvent*>(event));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_gfx_buffer_init(void* buffer, void* device, uint64_t size, void* pool, int64_t offset) {
    static_cast<nn::gfx::Buffer*>(buffer)->Init(static_cast<const nn::gfx::Device*>(device), size, pool, offset);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_gfx_pool_init(void* pool, void* device, const void* info) {
    static_cast<nn::gfx::MemoryPool*>(pool)->Init(static_cast<const nn::gfx::Device*>(device),
                                                  *static_cast<const nn::gfx::MemoryPoolInfoData*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_buffer_init(void* buffer, void* device, void* pool, uint32_t type, int64_t offset,
                                                                                    uint64_t size, int32_t copies, uint32_t usage) {
    static_cast<nn::vfx::TemporaryBuffer*>(buffer)->Init(static_cast<const nn::gfx::Device*>(device), pool, type, offset, size, copies, usage, {});
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_scene_method(void* view, void* holder, void* views, uint32_t method,
                                                                                       uint32_t variation, void* context, int32_t kind) {
    auto* pManager = static_cast<gsys::VfxManager*>(hr_pVfxManager);
    gsys::VfxManager::DrawSceneMethod(*static_cast<const gsys::VfxDrawView*>(view), static_cast<gsys::VfxGfxContext*>(holder),
                                      *static_cast<const gsys::VfxViewSet*>(views), method, variation,
                                      static_cast<gsys::VfxPassContext*>(context), static_cast<gsys::VfxViewKind>(kind), pManager, pManager);
}
// The game's factories are objects of one vtable pointer: the standard one in the gsys manager (+0x2230, f_80f6b850),
// given to RuntimeManager::Initialize, and gsys's own (f_80eeaac0), given to SetModuleFactory later (f_8087b4c0). Ours
// DEVIATION(vfx-module-factories-replaced)
// take their places (until the gsys manager's init is ported).
static_assert(sizeof(nn::vfx::DefaultModuleFactory) == 8);
static_assert(sizeof(gsys::VfxModuleFactory) == 8);
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_vfx_runtime_mgr_init(void* mgr, const void* info) {
    nn::vfx::RuntimeManagerInfo managerInfo = *static_cast<const nn::vfx::RuntimeManagerInfo*>(info);
    if (managerInfo.pModuleFactory != nullptr) {
        managerInfo.pModuleFactory =
            std::construct_at(reinterpret_cast<nn::vfx::DefaultModuleFactory*>(managerInfo.pModuleFactory));
    }
    return static_cast<nn::vfx::RuntimeManager*>(mgr)->Initialize(managerInfo) ? 1 : 0;
}
// The game's callback objects (gsys' one) become the host's, keeping what the game made in them; then the system's
// lists of them are built
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_system_register_callbacks(void* system, void* objects,
                                                                                                   uint64_t count) {
    auto** ppObjects = static_cast<nn::vfx::CallbackObject**>(objects);
    for (uint64_t i = 0; i < count; ++i) {
        if (ppObjects[i] != nullptr) std::construct_at(reinterpret_cast<gsys::VfxSystemCallback*>(ppObjects[i]));
    }
    static_cast<nn::vfx::System*>(system)->RegisterCallbackObjects(ppObjects, count);
}

extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_runtime_mgr_set_factory(void* mgr, void* factory) {
    nn::vfx::ModuleFactory* pFactory = nullptr;
    if (factory != nullptr) pFactory = std::construct_at(static_cast<gsys::VfxModuleFactory*>(factory));
    static_cast<nn::vfx::RuntimeManager*>(mgr)->SetModuleFactory(pFactory);
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_vfx_system_entry_resource(void* system, const void* data, int32_t id,
                                                                                                  const char* name, uint64_t name_len,
                                                                                                  uint64_t user_data) {
    return static_cast<nn::vfx::System*>(system)->EntryResource(
               data, id, user_data,
               name != nullptr ? std::string_view(name, name_len) : std::string_view())
               ? 1
               : 0;
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_vfx_handle_is_alive(const void* handle) {
    const auto* h = static_cast<const nn::vfx::EmitterSetHandle*>(handle);
    if (!h->pSet) return 0u;
    return (h->pSet->GetNumber() == h->number && h->pSet->IsAlive() && !h->pSet->IsFinished()) ? 1u : 0u;
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_draw_by_method(
    const void* fog, void* gfx, uint32_t index, uint32_t method, const void* view, const void* views, uint32_t width,
    uint32_t height) {
    static_cast<gsys::VfxManager*>(hr_pVfxManager)
        ->DrawByMethod(*static_cast<const gsys::VfxFogSet*>(fog), static_cast<gsys::VfxGfxContext*>(gfx), index, method,
                       *static_cast<const gsys::VfxDrawView*>(view), *static_cast<const gsys::VfxViewSet*>(views), width,
                       height);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_draw_view_kind_method(
    const void* view, void* gfx, uint32_t method, int32_t kind, const void* view_rows, const void* projection,
    const void* camera, int32_t cull_plane_set_index) {
    gsys::DrawVfxViewKindMethod(*static_cast<const gsys::VfxDrawView*>(view), static_cast<gsys::VfxGfxContext*>(gfx),
                                method, static_cast<gsys::VfxViewKind>(kind),
                                static_cast<const f32 (*)[4]>(view_rows),
                                static_cast<const f32 (*)[4]>(projection),
                                static_cast<const gsys::VfxCullCamera*>(camera), cull_plane_set_index,
                                static_cast<gsys::VfxManager*>(hr_pVfxManager),
                                *static_cast<const gsys::VfxPrimitiveTextures*>(hr_pSystemTextures));
}
