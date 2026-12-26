// Statically filled: a field that is missing is a compile error
#include "engine/engine_Calls.h"
#include "hos.h"
#include "image_symbols.h"

#pragma clang diagnostic error "-Wmissing-designated-field-initializers"

namespace engine {

namespace {

void* CodeOf(void (*pFunction)(struct GuestContext*)) { return reinterpret_cast<void*>(pFunction); }

}  // namespace

const Addresses addresses = {
    .pShadowBias = CodeOf(f_draw_bias_per_shape),
    .pDebugShapeDraw = CodeOf(f_debug_shape_draw),
    .pVfxBindFunction = CodeOf(f_vfx_gsys_bind),
    .pVfxNoBindFunction = CodeOf(f_vfx_manager_bind_default),
    .pScenePrepare = CodeOf(f_pass_vegetation_compute),
    .pSceneBeforeWater = CodeOf(f_pass_water_depth_copy),
    .pScenePhase = CodeOf(f_gsys_ColorCopyPass_DrawScenePhase),
    .pSceneEnd = CodeOf(f_pass_vrs_bilateral),
    .pSceneColorCopy = CodeOf(f_pass_copy_color_buffer),
    .pStaticShadowBias = CodeOf(f_gsys_LocalShadowManager_DrawStaticBiasPerShape),
    .pCascadeJobCall = CodeOf(f_gsys_SunShadowModule_CallCascadeJobs),
    .pObserverNothing = CodeOf(f_observer_nothing),
    .pVfxNothingA = CodeOf(f_vfx_nothing_a),
    .pVfxNothingB = CodeOf(f_vfx_nothing_b),
    .pPlayPolicyOnetime = CodeOf(f_g3d_play_policy_onetime),
    .pPlayPolicyLoop = CodeOf(f_g3d_play_policy_loop),
    .pShaderCompileMutexFinalize = CodeOf(f_gfx_shader_compile_mutex_finalize),
    .pGpuTimesItemDraw = CodeOf(f_gsys_DrawGpuTimesItem),
    .pEmptyItemMethod = CodeOf(f_layer_item_method_nothing),
    .pLayer3dDrawMethod = CodeOf(f_gsys_DrawLayer3D),
    .pVfxNoCallback = CodeOf(f_vfx_callback_nothing),
    .pWaterEffectsWait = CodeOf(f_gsys_WaitForEffectLists),
    .pFoliageShapeDraw = CodeOf(f_draw_delegate_gate_slot58),
    .pGraphicsAllocate = CodeOf(f_nv_graphics_allocate),
    .pGraphicsFree = CodeOf(f_nv_graphics_free),
    .pGraphicsReallocate = CodeOf(f_nv_graphics_reallocate),
    .pDevtoolsAllocate = CodeOf(f_nv_devtools_allocate),
    .pDevtoolsFree = CodeOf(f_nv_devtools_free),
    .pDevtoolsReallocate = CodeOf(f_nv_devtools_reallocate),
    .pPresentThreadMethod = CodeOf(f_agl_DisplayFrame_RunPresentThread),
    .pModelTextureChanged = CodeOf(f_gsys_OnModelTextureChanged),
    .pGraphicsDeviceNoOp = CodeOf(f_gfx_device_delegate_nothing),
};

bool IsInImage(u64 address) { return address - reinterpret_cast<u64>(hos_image_mem) < hos_image_end - hos_image_base; }

}  // namespace engine
