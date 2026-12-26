// The translated frame's entry points (docs/graphics/seam/frame-spine.md)
#include <bit>
#include <new>
#include "agl/agl_JobWork.h"
#include "hr_host.h"
#include "guest/guest_CallCounts.h"
#include "game_functions.h"
#include "game_vfx.h"

#include "agl/agl_Layer.h"
#include "agl/agl_LayerList.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_EnvBlendType.h"
#include "gsys/gsys_Foliage.h"
#include "nn/gfx/gfx_Buffer.h"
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
#include "tera/tera_GroundDraw.h"
#include "tera/tera_GroundSelect.h"
#include "tera/tera_NormalMap.h"
#include "ui2d/ui2d_Effects.h"
#include "ui2d/ui2d_GlyphTexture.h"
#include "ui2d/ui2d_LayerDraw.h"
#include "ui2d/ui2d_Picture.h"
#include "ui2d/ui2d_TextBox.h"

void hr_host_spine_setup(const spine_addresses* addresses) {
    engine::addresses = *addresses;
}
void hr_host_spine_record_frame(uint32_t parts) {
    gsys::RecordFrame(parts);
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
uint32_t hr_host_spine_vfx_handle_is_alive(const void* handle) {
    return static_cast<const nn::vfx::EmitterSetHandle*>(handle)->IsAlive() ? 1u : 0u;
}

// ---- What the foliage's code asks of the game (here, not in a file of its own: an object of the archive no entry
// pulls in would leave libs' weak versions linked)
namespace gsys {

bool GetGameDataBool(const NamedFlagTable& table, bool* pOut, u32 hash) {
    u8 out = *pOut ? 1 : 0;
    const bool found = (hrhost::guest::GetGameDataBool(&table, &out, hash) & 1) != 0;
    *pOut = out != 0;
    return found;
}
const f32* GetEnvValue(const void* pValue) {
    return &static_cast<const WmGlobalParam*>(pValue)->IndoorWindMultiplier();
}

}  // namespace gsys
