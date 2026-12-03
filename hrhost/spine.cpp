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
#include "nn/vfx/vfx_EmitterInit.h"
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

#include <memory>
#include <vector>

namespace gsys {
/// A copy of a pool that a job without effect (hr.spine_check) takes its list and memory from
class RenderJobCheck {
public:
    explicit RenderJobCheck(const agl::lyr::ListRecorder& pool)
        : m_pPool(std::make_unique<agl::lyr::ListRecorder>(pool)),
          m_pList(std::make_unique<agl::lyr::LayerList>()),
          m_Arenas(pool.pMemories, pool.pMemories + pool.memoryCount),
          m_Commands(pool.memoryCount),
          m_Controls(pool.memoryCount) {
        for (size_t i = 0; i < m_Arenas.size(); ++i) {
            agl::lyr::ListMemory& arena = m_Arenas[i];
            m_Commands[i].assign(arena.pCommandBanks, arena.pCommandBanks + arena.commandBankCount);
            m_Controls[i].assign(arena.pControlBanks, arena.pControlBanks + arena.controlBankCount);
            arena.pCommandBanks = m_Commands[i].data();
            arena.pControlBanks = m_Controls[i].data();
        }
        m_pPool->pMemories = m_Arenas.data();
        m_pPool->pLists = m_pList.get();
        m_pPool->listCount = 1;   // (an index past the count is list 0)
        if (pool.pReports != nullptr) {
            m_pReports = std::make_unique<agl::lyr::ListReports>(*pool.pReports);
            m_pPool->pReports = m_pReports.get();
        }
    }
    agl::lyr::ListRecorder& GetPool() { return *m_pPool; }

private:
    std::unique_ptr<agl::lyr::ListRecorder> m_pPool;
    std::unique_ptr<agl::lyr::LayerList> m_pList;
    std::unique_ptr<agl::lyr::ListReports> m_pReports;
    std::vector<agl::lyr::ListMemory> m_Arenas;
    std::vector<std::vector<agl::lyr::ListMemory::CommandBank>> m_Commands;
    std::vector<std::vector<agl::lyr::ListMemory::ControlBank>> m_Controls;
};
}  // namespace gsys

namespace {
thread_local std::unique_ptr<gsys::RenderJobCheck> t_pCheckPool;
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_check_pool_make(const void* pool) {
    t_pCheckPool = std::make_unique<gsys::RenderJobCheck>(*static_cast<const agl::lyr::ListRecorder*>(pool));
    return &t_pCheckPool->GetPool();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_check_pool_free(void*) { t_pCheckPool.reset(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_setup(const spine_nvn* procs, const spine_calls* calls, const spine_addresses* addresses) {
    nvn::SetProcs(*procs);
    engine::SetUp(hrhost::counted_calls(*calls), *addresses);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_list_record_post(void* display, void* layer, int32_t sort_key) {
    agl::lyr::Layer::Record(*static_cast<agl::lyr::LayerDisplay*>(display), *static_cast<agl::lyr::Layer*>(layer), sort_key);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_pre_draw(void* layer, void* step) {
    static_cast<agl::lyr::Layer*>(layer)->PreDraw(*static_cast<agl::lyr::LayerStep*>(step));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_item_step(void* layer, void* step) {
    static_cast<agl::lyr::Layer*>(layer)->DrawStep(*static_cast<agl::lyr::LayerStep*>(step));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_step_kind0(void* pipeline, void* step, int32_t view) {
    gsys::DrawLayer3DSetup(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_step_kind1(void* pipeline, int32_t view) {
    gsys::WriteLayer3DCamera(*static_cast<gsys::RenderPipeline*>(pipeline), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_lists_call(void* holder, const void* lists, int32_t count) {
    agl::lyr::CallLayerLists(*static_cast<agl::JobHolder*>(holder), static_cast<const agl::lyr::LayerList* const*>(lists), count);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_decals_static_shadow(void* pipeline, void* step, int32_t view) {
    gsys::DrawLayer3DDecalsStaticShadow(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_pass_opaque_xlu(void* pipeline, void* step, int32_t view) {
    gsys::DrawLayer3DOpaqueXlu(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_record_frame(uint32_t parts) {
    gsys::RecordFrame(parts);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_job_run(void* job) {
    static_cast<gsys::LayerJob*>(job)->Run();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_render_job(void* queue, void* holder, void* pool, const void* key, void* pass,
                                                                               const void* range, void* inline_arg, uint32_t dry) {
    if (dry != 0) {
        const agl::JobWork::DropScope drop;
        gsys::RenderJobCheck check(*static_cast<const agl::lyr::ListRecorder*>(pool));
        gsys::RecordRenderJob(*static_cast<gsys::RenderQueue*>(queue), *static_cast<agl::DrawHolder*>(holder), check.GetPool(),
                              *static_cast<const gsys::RenderPassKey*>(key), *static_cast<gsys::JobPass*>(pass),
                              *static_cast<const gsys::RenderJobRange*>(range), static_cast<gsys::PassInlineArg*>(inline_arg));
        return;
    }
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
extern "C" __attribute__((visibility("default"))) void hr_host_spine_base_resolution(void* scene, int32_t mode) {
    gsys::SetBaseResolution(*static_cast<gsys::RmScene*>(scene), mode);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_resolution_restart(void* scene) {
    gsys::RestartResolution(*static_cast<gsys::RmScene*>(scene));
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
extern "C" __attribute__((visibility("default"))) void hr_host_spine_sun_shadow_pass(void* shadow, void* holder, void* view) {
    static_cast<gsys::SunShadowModule*>(shadow)->DrawPass(static_cast<agl::JobHolder*>(holder), *static_cast<gsys::RmViewRecord*>(view));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_pass_jobs(void* view, void* holder, uint32_t pass) {
    return gsys::CallPassJobs(*static_cast<gsys::RmViewRecord*>(view), *static_cast<agl::DrawHolder*>(holder), pass);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_pass_key(void* view, void* holder, const void* key) {
    gsys::DrawPassKey(*static_cast<gsys::RmViewRecord*>(view), *static_cast<agl::DrawHolder*>(holder), *static_cast<const gsys::PassCallKey*>(key));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_pass_inline(void* queue, void* holder, const void* key, void* pass,
                                                                                const void* range, uint32_t flags, void* out, void* inline_arg) {
    gsys::RecordPassInline(*static_cast<gsys::RenderQueue*>(queue), *static_cast<agl::DrawHolder*>(holder),
                           *static_cast<const gsys::RenderPassKey*>(key), *static_cast<gsys::JobPass*>(pass),
                           *static_cast<const gsys::RenderJobRange*>(range), flags, static_cast<u32*>(out),
                           static_cast<gsys::PassInlineArg*>(inline_arg));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_material_bind(void* context, const void* item) {
    return gsys::BindMaterial(*static_cast<gsys::JobContext*>(context), *static_cast<const gsys::SetupShapeItem*>(item));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_scene_layers(void* pipeline, void* step, int32_t view) {
    gsys::DrawLayer3DSceneLayers(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_post_effects(void* pipeline, void* step, int32_t view) {
    gsys::DrawLayer3DEffects(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_step_kind9(void* pipeline, void* step, int32_t view) {
    gsys::DrawLayer3DLast(*static_cast<gsys::RenderPipeline*>(pipeline), *static_cast<agl::lyr::LayerStep*>(step), view);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_lists_sort_and_call(void* display, void* holder, uint32_t sorts) {
    static_cast<agl::lyr::LayerDisplay*>(display)->CallLists(*static_cast<agl::DrawHolder*>(holder), (sorts & 1) != 0);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_env_block_write(void* pass, int32_t index) {
    static_cast<gsys::RmViewRecord*>(pass)->WriteEnvBlock(index);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_lists_caller(void* renderer, void* holder, uint32_t display) {
    static_cast<agl::lyr::LayerRenderer*>(renderer)->CallLists(*static_cast<agl::DrawHolder*>(holder), display);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_smaa(void* smaa, void* holder, void* color, uint64_t size, void* output,
                                                                         uint64_t offset, uint32_t flags) {
    const auto pair = [](uint64_t v) { return gsys::SmaaRenderer::Size{static_cast<s32>(v), static_cast<s32>(v >> 32)}; };
    static_cast<gsys::SmaaRenderer*>(smaa)->Draw(*static_cast<agl::DrawHolder*>(holder), *static_cast<agl::DynamicTexture*>(color), pair(size),
                                                 *static_cast<agl::DynamicTexture*>(output), pair(offset), flags);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_system_bind(const void* camera) {
    gsys::BindVfxSystemResources(*static_cast<const nn::vfx::CameraBlock*>(camera));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_vfx_particle_draw(void* renderer, void* command, void* info) {
    return static_cast<nn::vfx::ParticleRenderer*>(renderer)->DrawParticles(static_cast<nn::gfx::CommandBuffer*>(command),
                                                                        *static_cast<nn::vfx::RenderInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_vfx_renderer_setup(void* renderer, void* command, void* info) {
    return static_cast<nn::vfx::Renderer*>(renderer)->SetupDraw(static_cast<nn::gfx::CommandBuffer*>(command),
                                                                     *static_cast<nn::vfx::RenderInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_constants_write(const void* block, void* ring, uint64_t alignment, void* out) {
    *static_cast<ui2d::ConstantsRef*>(out) =
        static_cast<const ui2d::PaneConstants*>(block)->Write(*static_cast<ui2d::ConstantRing*>(ring), alignment);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_view_constants(void* view, void* ring) {
    static_cast<ui2d::View*>(view)->WriteConstants(*static_cast<ui2d::ConstantRing*>(ring));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_picture_masks(void* picture, void* ring) {
    static_cast<ui2d::Picture*>(picture)->WriteMasks(*static_cast<ui2d::ConstantRing*>(ring));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_text_glyphs(void* glyphs, void* ring) {
    static_cast<ui2d::TextGlyphs*>(glyphs)->Write(*static_cast<ui2d::ConstantRing*>(ring));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_effect_constants(void* effects, void* ring, int32_t buffer) {
    static_cast<ui2d::Effects*>(effects)->WriteConstants(*static_cast<ui2d::ConstantRing*>(ring), buffer);
}
/// (hr.spine_check: what stands at an address of the constants' memory)
extern "C" __attribute__((visibility("default"))) const void* hr_host_spine_ui_ring_data(const void* ring, uint64_t address) {
    const auto& memory = *static_cast<const ui2d::ConstantRing*>(ring);
    return static_cast<const u8*>(nvn::GetProcs().BufferMap(memory.pBuffer->GetHandle())) + (address - memory.address.GetValue());
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_constants_memory(void* memory, void* heap, const void* sizes) {
    static_cast<ui2d::ConstantMemory*>(memory)->Init(heap, *static_cast<const ui2d::ConstantMemory::Sizes*>(sizes));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_constants_swap(void* memory) { static_cast<ui2d::ConstantMemory*>(memory)->Swap(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_ring_empty(void* memory) { static_cast<ui2d::ConstantRing*>(memory)->Empty(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_scratch_empty(void* memory) { static_cast<ui2d::ConstantMemory::Scratch*>(memory)->Empty(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_glyphs_make(void* texture, const void* info) {
    static_cast<ui2d::GlyphTexture*>(texture)->Make(*static_cast<const ui2d::GlyphTexture::MakeInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_glyphs_end(void* texture, const void* info) {
    static_cast<ui2d::GlyphTexture*>(texture)->End(*static_cast<const ui2d::GlyphTexture::EndInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_glyphs_begin_plots(void* texture) { static_cast<ui2d::GlyphTexture*>(texture)->BeginPlots(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_glyphs_plot(void* texture, const void* picture, void* place, int missing, const void* style, const void* sizes, int character) {
    static_cast<ui2d::GlyphTexture*>(texture)->Plot(*static_cast<const ui2d::GlyphPicture*>(picture), *static_cast<ui2d::GlyphPlace*>(place),
                                                    missing != 0, *static_cast<const ui2d::GlyphStyle*>(style),
                                                    *static_cast<const ui2d::CharacterSizes*>(sizes), character);
}
extern "C" __attribute__((visibility("default"))) int hr_host_spine_ui_glyphs_end_plots(void* texture) {
    return static_cast<ui2d::GlyphTexture*>(texture)->EndPlots() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) const void* hr_host_spine_ui_glyphs_texels(const void* texture) { return static_cast<const ui2d::GlyphTexture*>(texture)->GetPlotted(); }
extern "C" __attribute__((visibility("default"))) void hr_host_spine_shader_params(void* params, int32_t buffer) {
    static_cast<ui2d::ShaderParams*>(params)->Update(buffer);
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
    return static_cast<const tera::NormalMapResource*>(maker)->Draw(*static_cast<agl::DrawHolder*>(holder), *static_cast<const agl::RegisteredTextureData*>(target),
                                                                    static_cast<const tera::Resource* const*>(resources));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_terrain_draw(void* drawable, uint32_t view, const void* args) {
    static_cast<tera::Drawable*>(drawable)->DrawShape(view, *static_cast<const tera::DrawArgs*>(args));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_ui_layout_draw(const void* drawer, const void* info, void* commands) {
    static_cast<const ui2d::LayoutLayerDrawer*>(drawer)->Draw(*static_cast<const ui2d::ItemDrawInfo*>(info),
                                                             *static_cast<nn::gfx::CommandBuffer*>(commands));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_smaa_upscaled(void* smaa, void* holder, void* color, uint64_t size,
                                                                                  void* output, uint64_t output_size, uint64_t view_size) {
    const auto pair = [](uint64_t v) { return gsys::SmaaRenderer::Size{static_cast<s32>(v), static_cast<s32>(v >> 32)}; };
    static_cast<gsys::SmaaRenderer*>(smaa)->DrawUpscaled(*static_cast<agl::DrawHolder*>(holder), *static_cast<agl::DynamicTexture*>(color),
                                                         pair(size), *static_cast<agl::DynamicTexture*>(output), pair(output_size),
                                                         pair(view_size));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_layer_target_begin(void* step) {
    static_cast<agl::lyr::TargetBegin*>(step)->Begin();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_half_color(void* config, void* holder, uint32_t view_slot, uint32_t kind) {
    gsys::DrawHalfColor(*static_cast<gsys::RenderPassConfig*>(config), *static_cast<agl::DrawHolder*>(holder), view_slot, kind);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_scene_source_draw(void* source, void* holder, uint32_t view_slot, void* view) {
    static_cast<const gsys::SceneDispatchSource*>(source)->Draw(*static_cast<agl::DrawHolder*>(holder), view_slot, *static_cast<gsys::RmViewRecord*>(view));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_fog_reduced(void* source, void* holder, uint32_t view_slot, void* view) {
    static_cast<const gsys::SceneDispatchSource*>(source)->DrawReduced(*static_cast<agl::DrawHolder*>(holder), view_slot, *static_cast<gsys::RmViewRecord*>(view));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_wet_mask(void* pass, void* holder, uint32_t view_slot, const void* input) {
    static_cast<gsys::WetMask*>(pass)->Draw(*static_cast<agl::DrawHolder*>(holder), view_slot, *static_cast<const gsys::WetMask::Input*>(input));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_reflection(void* reflection, void* holder, uint32_t view_slot, const void* buffer) {
    static_cast<gsys::Reflection*>(reflection)->Draw(*static_cast<agl::DrawHolder*>(holder), view_slot, *static_cast<const agl::RenderBuffer*>(buffer));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_reflection_channels(const void* reflection, void* channels) {
    *static_cast<gsys::ReflectionChannels*>(channels) = static_cast<const gsys::Reflection*>(reflection)->GetChannels();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_light_visibility(void* shadows, void* holder, const void* input) {
    static_cast<gsys::LocalShadowManager*>(shadows)->CountLightVisibility(*static_cast<agl::DrawHolder*>(holder), *static_cast<const gsys::LocalShadowVisibilityInput*>(input));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_shadow_map(void* map, void* holder, uint32_t mode) {
    static_cast<gsys::LocalShadowMap*>(map)->Begin(*static_cast<agl::DrawHolder*>(holder), (mode & 1) != 0);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_shadow_bias(void* shadows, const void* draw) {
    static_cast<gsys::LocalShadowManager*>(shadows)->DrawBiasPerShape(*static_cast<const gsys::PassShapeDraw*>(draw));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_static_shadow_bias(void* shadows, const void* draw) {
    static_cast<gsys::LocalShadowManager*>(shadows)->DrawStaticBiasPerShape(*static_cast<const gsys::PassShapeDraw*>(draw));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_skin_shading(void* pass, void* holder, void* view, void* config) {
    static_cast<gsys::SkinShading*>(pass)->Draw(*static_cast<agl::DrawHolder*>(holder), *static_cast<gsys::RmViewRecord*>(view),
                                                *static_cast<gsys::RenderPassConfig*>(config));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_deferred_lighting(const void* pass, void* holder, const void* input) {
    static_cast<const gsys::DeferredLighting*>(pass)->Draw(*static_cast<agl::DrawHolder*>(holder),
                                                           *static_cast<const gsys::DeferredLighting::Input*>(input));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_lens_flare_occlusion(void* occlusion, void* holder, uint32_t view, void* depth) {
    static_cast<gsys::LensFlareOcclusion*>(occlusion)->Draw(*static_cast<agl::DrawHolder*>(holder), view, *static_cast<agl::RenderTarget*>(depth));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_lens_flare(void* flare, void* holder, uint32_t view, void* buffer, const void* viewport, const void* occlusion) {
    static_cast<gsys::LensFlare*>(flare)->Draw(*static_cast<agl::DrawHolder*>(holder), view, *static_cast<agl::RenderBuffer*>(buffer),
                                               *static_cast<const agl::Viewport*>(viewport), *static_cast<const gsys::LensFlareOcclusion*>(occlusion));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_bloom(void* bloom, void* holder, uint32_t view, const void* argument, uint32_t is_kept) {
    static_cast<gsys::Bloom*>(bloom)->DrawPass(*static_cast<agl::DrawHolder*>(holder), view, *static_cast<const gsys::BloomDrawArg*>(argument), is_kept);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_dof(void* stage, void* holder, void* draw) {
    static_cast<gsys::DofStage*>(stage)->DrawFinal(*static_cast<agl::DrawHolder*>(holder), *static_cast<gsys::DofDraw*>(draw));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_gpu_cull(void* cull, void* holder, void* input) {
    static_cast<gsys::GpuCull*>(cull)->Dispatch(*static_cast<agl::DrawHolder*>(holder), *static_cast<const gsys::GpuCull::Input*>(input));
}
extern "C" __attribute__((visibility("default"))) uint32_t hr_host_spine_color_copy_capturing(const void* pass) {
    return static_cast<const gsys::ColorCopyPass*>(pass)->IsCapturing() ? 1 : 0;
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_color_copy(void* pass, const void* event) {
    static_cast<gsys::ColorCopyPass*>(pass)->Handle(*static_cast<const gsys::ColorCopyEvent*>(event));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_scene_phase(void* scene, const void* event) {
    static_cast<gsys::ColorCopyPass*>(scene)->DrawPhase(*static_cast<const gsys::ColorCopyEvent*>(event));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_cube_face(void* scene, const void* event) {
    static_cast<gsys::ColorCopyPass*>(scene)->DrawCubeFace(*static_cast<const gsys::CubeFaceDrawEvent*>(event));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_scene_end(void* scene, const void* event) {
    static_cast<gsys::ColorCopyPass*>(scene)->DrawEnd(*static_cast<const gsys::ColorCopyEvent*>(event));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_stars(void* stars, void* holder, void* view) {
    static_cast<gsys::Stars*>(stars)->Draw(*static_cast<agl::DrawHolder*>(holder), *static_cast<gsys::RmViewRecord*>(view));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_scene_dispatch(void* pass, void* holder, void* config) {
    static_cast<gsys::SceneDispatch*>(pass)->Dispatch(*static_cast<agl::DrawHolder*>(holder), *static_cast<const gsys::RenderPassConfig*>(config));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_copy_texture(void* from, void* holder, void* to) {
    gsys::CopyTexture(*static_cast<agl::DrawHolder*>(holder), *static_cast<const agl::DynamicTexture*>(from), *static_cast<const agl::DynamicTexture*>(to));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_gfx_buffer_init(void* buffer, void* device, uint64_t size, void* pool, int64_t offset) {
    static_cast<nn::gfx::Buffer*>(buffer)->Init(static_cast<const nn::gfx::Device*>(device), size, pool, offset);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_gfx_buffer_finalize(void* buffer) {
    static_cast<nn::gfx::Buffer*>(buffer)->Finalize();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_gfx_pool_init(void* pool, void* device, const void* info) {
    static_cast<nn::gfx::MemoryPool*>(pool)->Init(static_cast<const nn::gfx::Device*>(device),
                                                  *static_cast<const nn::gfx::MemoryPoolInfoData*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_gfx_pool_finalize(void* pool) {
    static_cast<nn::gfx::MemoryPool*>(pool)->Finalize();
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_emitter_buffer_init(void* buffer, void* device, void* mapped, uint64_t address, uint64_t extra,
                                                                                             int64_t size, int32_t copies, uint32_t usage) {
    static_cast<nn::vfx::EmitterBuffer*>(buffer)->Init(static_cast<const nn::gfx::Device*>(device), static_cast<u8*>(mapped),
                                                       nn::gfx::GpuAddress(address, extra), size, copies, usage);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_buffer_init(void* buffer, void* device, void* pool, uint32_t type, int64_t offset,
                                                                                    uint64_t size, int32_t copies, uint32_t usage) {
    static_cast<nn::vfx::TemporaryBuffer*>(buffer)->Init(static_cast<const nn::gfx::Device*>(device), pool, type, offset, size, copies, usage, {});
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_buffer_finalize(void* buffer) {
    static_cast<nn::vfx::TemporaryBuffer*>(buffer)->Finalize();
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_vfx_set_create(void* set, const void* owner, int32_t number, const void* info) {
    return static_cast<nn::vfx::EmitterSet*>(set)->Create(*static_cast<const nn::vfx::EmitterSetOwner*>(owner), number,
                                                          *static_cast<const nn::vfx::EmitterSetCreateInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) int32_t hr_host_spine_vfx_set_init(void* set, void* info) {
    return static_cast<nn::vfx::EmitterSet*>(set)->Init(*static_cast<nn::vfx::EmitterSetCalcInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_set_init_pending(void* set, void* info) {
    static_cast<nn::vfx::EmitterSet*>(set)->InitPendingEmitters(*static_cast<nn::vfx::EmitterSetCalcInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_set_write(void* set, int32_t copy, void* info) {
    static_cast<nn::vfx::EmitterSet*>(set)->WriteEngineGpuData(copy, *static_cast<const nn::vfx::SetGpuWriteInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_compute(void* emitter, void* command, void* info) {
    static_cast<nn::vfx::Emitter*>(emitter)->DispatchCompute(*static_cast<nn::gfx::CommandBuffer*>(command), *static_cast<nn::vfx::ComputeInfo*>(info));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_before_water(void* pass, void* event) {
    gsys::DrawBeforeWater(*static_cast<gsys::ColorCopyPass*>(pass), *static_cast<const gsys::BeforeWaterEvent*>(event));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_fluid_effects(void* fluid, void* holder, uint32_t slot, void* view, int32_t is_fog) {
    const auto draw = is_fog != 0 ? gsys::DrawFluidFogEffects : gsys::DrawFluidVelocityEffects;
    draw(*static_cast<gsys::EnvFluid*>(fluid), *static_cast<agl::DrawHolder*>(holder), slot, *static_cast<const gsys::RmViewRecord*>(view));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_vfx_scene_method(void* view, void* holder, void* views, uint32_t method,
                                                                                       uint32_t variation, void* context, int32_t kind) {
    auto* pManager = *static_cast<gsys::VfxManager* const*>(engine::GetAddresses().pVfxManager);
    gsys::VfxManager::DrawSceneMethod(*static_cast<const gsys::VfxDrawView*>(view), static_cast<gsys::VfxGfxContext*>(holder),
                                      *static_cast<const gsys::VfxViewSet*>(views), method, variation,
                                      static_cast<gsys::VfxPassContext*>(context), static_cast<gsys::VfxViewKind>(kind), pManager, pManager);
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_tone_mapping(void* pass, void* holder, void* input) {
    static_cast<const gsys::ToneMapping*>(pass)->Draw(*static_cast<agl::DrawHolder*>(holder), *static_cast<const gsys::ToneMapping::Input*>(input));
}
extern "C" __attribute__((visibility("default"))) uint64_t hr_host_spine_main_screen(void* screen, void* holder) {
    return reinterpret_cast<uint64_t>(static_cast<const agl::MainScreen*>(screen)->Draw(*static_cast<agl::DrawHolder*>(holder)));
}
extern "C" __attribute__((visibility("default"))) void hr_host_spine_window_blit(void* blit, void* holder, void* window) {
    static_cast<const agl::WindowBlit*>(blit)->Draw(*static_cast<agl::DrawHolder*>(holder), *static_cast<agl::BlitWindow*>(window));
}
extern "C" __attribute__((visibility("default"))) void* hr_host_spine_light_prepass_textures(void* receiver, void* holder, uint32_t viewSlot,
                                                                                           uint32_t width, uint32_t height) {
    return static_cast<gsys::scene::ReceiverWithMode*>(receiver)->AllocateTextures(*static_cast<agl::DrawHolder*>(holder), viewSlot, width, height);
}
