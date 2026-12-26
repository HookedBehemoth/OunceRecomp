/* Game patch: the translated frame (docs/graphics/seam/frame-spine.md). Each function below runs libs' code
   (hrhost) instead of the game's, on the game's objects and threads; the commands it records are the renderer's own calls,
   and what is not translated yet runs in the game (engine_CallList.h) */
#include <stdio.h>
#include <string.h>
#include "hos.h"
#include "image_symbols.h"
#include "os.h"
#include "patches.h"
#include "renderer.h"
#include "ounce/ounce_Settings.h"
#include "../../../hrhost/hr_host.h"
#include "../../../libs/include/engine/engine_CallList.h"

uint64_t hos_tls_value(uint32_t slot);        /* libs/src/os/os_Thread.cpp */

#define ARG(a) (uint64_t)(uintptr_t)(a)

float oot_sun_shadow_scale(void);   /* graphics.c */
extern volatile int hos_fixed_resolution, hos_dynres_runs;   /* (frame_rate.c) */
extern volatile uint32_t hos_fixed_scale_bits;
float hr_host_fixed_render_scale(void) {
    float f;
    const uint32_t u = hos_fixed_scale_bits;
    memcpy(&f, &u, 4);
    return hos_fixed_resolution ? f : 0.0f;
}
void hr_host_dynamic_resolution_ran(void) { hos_dynres_runs++; }
uint64_t oot_picture_size(void), oot_window_frame_size(void);   /* oot_probes.c */
uint64_t hr_host_picture_size(void) { return oot_picture_size(); }
uint32_t oot_display_refresh(void);
uint32_t hr_host_display_refresh_wanted(void *settings) {
    (void)settings;
    return oot_display_refresh();
}
uint64_t hr_host_window_frame_size(void) { return oot_window_frame_size(); }
void oot_rt_pool_config(uint64_t config);   /* oot_probes.c */
void hr_host_scale_rt_pool(void *task) { oot_rt_pool_config(ARG(task)); }
float oot_frame_step(float base, float quotient);   /* oot_probes.c */
float hr_host_global_step(float base, float quotient) { return oot_frame_step(base, quotient); }
uint64_t oot_frame_end_tick(uint64_t module);   /* frame_sleep.c */
uint64_t hr_host_frame_end_tick(void *module) { return oot_frame_end_tick(ARG(module)); }
float hr_host_sun_shadow_scale(void) { return oot_sun_shadow_scale(); }

/* ---- the operating system, and the renderer */
uint32_t hr_engine_worker_index(void) {   /* (the engine's: its TLS slot's value - 1, else the core) */
    const uint64_t v = hos_tls_value(g_worker_tls_slot);
    return v ? (uint32_t)(v - 1) : (uint32_t)hos_current_core(0);
}
void hos_oot_save_picture_viewport(int32_t *x, int32_t *y, uint32_t *width, uint32_t *height);   /* oot_probes.c */
void hr_host_adjust_viewport(int32_t *x, int32_t *y, uint32_t *width, uint32_t *height) { hos_oot_save_picture_viewport(x, y, width, height); }
float hr_host_local_shadow_scale(void) { return oot_local_shadow_scale(); }
void hr_engine_fatal(const char *message) { hos_fatal(NULL, "frame spine: %s", message); }

struct spine_addresses {   /* engine::Addresses: the one list, engine_CallList.h */
#define ENGINE_ADDRESS(name) void *name;
    ENGINE_ADDRESS_LIST(ENGINE_ADDRESS)
#undef ENGINE_ADDRESS
};

void frame_spine_init(void) {
    static spine_addresses a;
    a.pImageBegin = IMG_PTR(hos_image_base), a.pImageEnd = IMG_PTR(hos_image_end), a.pShadowBias = (void *)CODE_PTR(f_draw_bias_per_shape), a.pDebugShapeDraw = (void *)CODE_PTR(f_debug_shape_draw), a.pVfxBindFunction = (void *)CODE_PTR(f_vfx_gsys_bind), a.pStaticShadowBias = (void *)CODE_PTR(f_gsys_LocalShadowManager_DrawStaticBiasPerShape);
    a.pScenePrepare = (void *)CODE_PTR(f_pass_vegetation_compute), a.pSceneBeforeWater = (void *)CODE_PTR(f_pass_water_depth_copy), a.pScenePhase = (void *)CODE_PTR(f_gsys_ColorCopyPass_DrawScenePhase), a.pSceneEnd = (void *)CODE_PTR(f_pass_vrs_bilateral), a.pSceneColorCopy = (void *)CODE_PTR(f_pass_copy_color_buffer);
    a.pCascadeJobCall = (void *)CODE_PTR(f_sun_shadow_cascade_job_call);
    a.pObserverNothing = (void *)CODE_PTR(f_observer_nothing);
    a.pVfxNothingA = (void *)CODE_PTR(f_vfx_nothing_a);
    a.pVfxNothingB = (void *)CODE_PTR(f_vfx_nothing_b);
    a.pPlayPolicyOnetime = (void *)CODE_PTR(f_g3d_play_policy_onetime), a.pPlayPolicyLoop = (void *)CODE_PTR(f_g3d_play_policy_loop);
    a.pShaderCompileMutexFinalize = (void *)CODE_PTR(f_gfx_shader_compile_mutex_finalize);
    a.pGpuTimesItemDraw = (void *)CODE_PTR(f_gsys_DrawGpuTimesItem), a.pEmptyItemMethod = (void *)CODE_PTR(f_layer_item_method_nothing);
    a.pGraphicsAllocate = (void *)CODE_PTR(f_nv_graphics_allocate), a.pGraphicsFree = (void *)CODE_PTR(f_nv_graphics_free), a.pGraphicsReallocate = (void *)CODE_PTR(f_nv_graphics_reallocate);
    a.pDevtoolsAllocate = (void *)CODE_PTR(f_nv_devtools_allocate), a.pDevtoolsFree = (void *)CODE_PTR(f_nv_devtools_free), a.pDevtoolsReallocate = (void *)CODE_PTR(f_nv_devtools_reallocate);
    a.pPresentThreadMethod = (void *)CODE_PTR(f_agl_DisplayFrame_RunPresentThread);
    a.pModelTextureChanged = (void *)CODE_PTR(f_gsys_OnModelTextureChanged);
    a.pGraphicsDeviceNoOp = (void *)CODE_PTR(f_gfx_device_delegate_nothing);
    a.pLayer3dDrawMethod = (void *)CODE_PTR(f_gsys_DrawLayer3D), a.pVfxNoCallback = (void *)CODE_PTR(f_vfx_callback_nothing);
    a.pWaterEffectsWait = (void *)CODE_PTR(f_gsys_WaitForEffectLists), a.pFoliageShapeDraw = (void *)CODE_PTR(f_draw_delegate_gate_slot58);
#define ENGINE_ADDRESS(name) \
    if (!a.name) hos_fatal(NULL, "frame spine: engine::Addresses::%s is not filled (engine_CallList.h's row without its line here)", #name);
    ENGINE_ADDRESS_LIST(ENGINE_ADDRESS)
#undef ENGINE_ADDRESS
    extern uint8_t hr_pInlineCommands[];
    const uint32_t inlined = *(const uint32_t *)hr_pInlineCommands;
    if (inlined)
        hos_fatal(NULL, "the translated frame: the game's NVN code writes command memory itself (g_84ca2dd8 is %u), which libs does not do", inlined);
    hr_host_spine_setup(&a);
    hos_log("frame spine: on");
}

/* ---- the node's parts 9, 0xa and 0xf of job_scheduler, in its order, with nothing between them: their bits are taken out of the node's
   word (w23) before the game tests it, and libs runs them where the last one is tested. The game keeps its own state and goes on after it */
enum { NODE_PARTS = 1 << 9 | 1 << 10 | 1 << 15 };
static _Thread_local uint32_t t_parts;
PATCH_AT(0x80080868, word(0xb94012d7), after, w23, spine_node_begin, w23) {
    t_parts = w23 & NODE_PARTS;
    /* (a word with no bits left would skip the node: bit 31, which nothing tests, stands in for the ones taken out) */
    return t_parts ? (w23 & ~(uint32_t)NODE_PARTS) | 1u << 31 : w23;
}
PATCH_AT(0x800809d4, word(0x5280003c), after, none, spine_node_parts, guest(computed)) {
    const uint32_t parts = t_parts;
    t_parts = 0;
    if (parts) hr_host_spine_record_frame(parts);
}
