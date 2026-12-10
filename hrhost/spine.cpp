// The translated frame's entry points (docs/graphics/seam/frame-spine.md)
#include <bit>
#include <new>
#include "agl/agl_JobWork.h"
#include "hr_host.h"
#include "spine_calls.h"
#include "game_scene.h"
#include "game_vfx.h"

#include "agl/agl_Layer.h"
#include "agl/agl_LayerList.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_Foliage.h"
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

extern "C" volatile uint64_t hos_res_module;   // (games/oot/patches/frame_rate.c)

void hrhost::UpdateScene(gsys::RmScene& scene, bool isPaused) {
    hos_res_module = reinterpret_cast<uintptr_t>(&scene);
    gsys::UpdateScene(scene, isPaused);
}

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
extern "C" __attribute__((visibility("default"))) void hr_host_spine_gfx_pool_init(void* pool, void* device, const void* info) {
    static_cast<nn::gfx::MemoryPool*>(pool)->Init(static_cast<const nn::gfx::Device*>(device),
                                                  *static_cast<const nn::gfx::MemoryPoolInfoData*>(info));
}
// (hrhost/game_vfx.h)
static_assert(sizeof(nn::vfx::DefaultModuleFactory) == 8);
static_assert(sizeof(gsys::VfxModuleFactory) == 8);
bool hrhost::InitVfxRuntime(nn::vfx::RuntimeManager& manager, const nn::vfx::RuntimeManagerInfo& info) {
    nn::vfx::RuntimeManagerInfo managerInfo = info;
    if (managerInfo.pModuleFactory != nullptr) managerInfo.pModuleFactory = new (managerInfo.pModuleFactory) nn::vfx::DefaultModuleFactory;
    return manager.Initialize(managerInfo);
}
void hrhost::RegisterVfxCallbacks(nn::vfx::System& system, nn::vfx::CallbackObject** ppObjects, u64 count) {
    for (u64 i = 0; i < count; ++i) {
        if (ppObjects[i] != nullptr) new (ppObjects[i]) gsys::VfxSystemCallback;
    }
    system.RegisterCallbackObjects(ppObjects, count);
}
void hrhost::SetVfxModuleFactory(nn::vfx::RuntimeManager& manager, nn::vfx::ModuleFactory* pFactory) {
    manager.SetModuleFactory(pFactory != nullptr ? new (pFactory) gsys::VfxModuleFactory : nullptr);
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
    return static_cast<const nn::vfx::EmitterSetHandle*>(handle)->IsAlive() ? 1u : 0u;
}

// ---- What the foliage's code asks of the game (here, not in a file of its own: an object of the archive no entry
// pulls in would leave libs' weak versions linked)
namespace gsys {

bool GetGameDataBool(const NamedFlagTable& table, bool* pOut, u32 hash) {
    u8 out = *pOut ? 1 : 0;
    const bool found = (engine::game_data_bool(&table, &out, hash) & 1) != 0;
    *pOut = out != 0;
    return found;
}
const f32* GetEnvValue(const void* pValue) {
    return &agl::utl::GetInheritedValue(static_cast<const WmGlobalParam*>(pValue), &WmGlobalParam::foliageValue,
                                        &WmGlobalParam::ownFoliageValue, WmGlobalParamTypeId);
}
// DEVIATION(foliage-env-value-key)
u64 GetCurrentEnvValueKey() { return 0; }   // (the one name is the game's: FindEnvValue)
const void* FindEnvValue(const u64*) { return engine::wm_global_param(); }

}  // namespace gsys
