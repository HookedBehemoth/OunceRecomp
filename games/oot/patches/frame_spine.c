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
#include "ounce/ounce_TexturePlaces.h"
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
uint32_t oot_display_refresh(uint64_t config);
uint32_t hr_host_display_refresh_wanted(void *settings) { return oot_display_refresh(ARG(settings)); }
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
uint32_t hr_host_park_frames(void) {
    const int v = (int)setting_int(SET_RT_PARK_FRAMES);
    return v > 0 ? (uint32_t)v : 1;
}
uint32_t hr_host_park_fill(void) {
    const int v = (int)setting_int(SET_RT_PARK_FILL);
    return v > 0 ? (uint32_t)v : 100;
}
uint64_t dta_alloc_libs(uint64_t caller, uint64_t dta, uint64_t holder, uint64_t desc, uint64_t flags) {
    return ARG(ounce_dta_alloc(GP(dta), GP(holder), GP(desc), (uint32_t)flags, caller));
}
/* A texture of a place both the game's code and libs' allocate at: libs' allocator knows it by the game's return address and
   the address of its name, so both take the same memory */
#define SPINE_TEXTURE_PLACES(X) \
    X(RawDepthFull, 0x8067aabc, 0x83e24577) \
    X(RawDepthHalf, 0x8067aabc, 0x83caec70) \
    X(RawDepthQuarter, 0x8067aabc, 0x83cbd3c0) \
    X(LinearDepthFull, 0x80679bf4, 0x83d47493) \
    X(LinearDepthHalf, 0x80679bf4, 0x83e09464) \
    X(LinearDepthQuarter, 0x80679bf4, 0x83dc7cba) \
    X(EdgeAdjust, 0x8351d2dc, 0x83d146ed) \
    X(BlurAdjust, 0x8351d320, 0x83ce35f2) \
    X(DepthRange, 0x802a50c8, 0x83d20fef) \
    X(LightingBlur0, 0x8066ca8c, 0x83dfb61b) \
    X(LightingBlur1, 0x8066cae0, 0x83d7a598) \
    X(LightingReduce, 0x8066cb34, 0x83d39701) \
    X(SkinShadingLevels, 0x8028ee24, 0x83d46499) \
    X(SkinBlur0, 0x8028cbb0, 0x83dfb61b) \
    X(SkinBlur1, 0x8028cbf8, 0x83d7a598) \
    X(SkinReduce, 0x8028cc44, 0x83d39701) \
    X(SkinShading, 0x8028ccb8, 0x83d46499) \
    X(GBufferAlbedo, 0x8067d180, 0x83cbd819) \
    X(GBufferNormal, 0x8067d180, 0x83e324aa) \
    X(GBufferMaterialId, 0x8067d180, 0x83d14b76) \
    X(GBufferEmission, 0x8067d180, 0x83d2e331) \
    X(GBufferShadow, 0x8067d180, 0x83d7b9ba) \
    X(GBufferDrawnAlbedo, 0x835b400c, 0x83cbd819) \
    X(GBufferDrawnNormal, 0x835b400c, 0x83e324aa) \
    X(GBufferDrawnMaterialId, 0x835b400c, 0x83d14b76) \
    X(GBufferDrawnEmission, 0x835b400c, 0x83d2e331) \
    X(GBufferDrawnShadow, 0x835b400c, 0x83d7b9ba) \
    X(OutlineDepth, 0x836ba5a4, 0x83def9d1) \
    X(ReducedColor, 0x8027f838, 0x83d086fb) \
    X(ReducedQuarterColor, 0x836c4810, 0x83de2e90) \
    X(FrameCopy, 0x80278fdc, 0x83cf68f7) \
    X(WetMask, 0x80669d24, 0x83d7a504) \
    X(SnapshotColor, 0x8065b284, 0x83d7a59e) \
    X(SnapshotDepth, 0x8065b2dc, 0x83d6d5e9) \
    X(SnapshotAlpha, 0x8065b914, 0x83d200af) \
    X(SnapshotStrokes, 0x8065bc8c, 0x83d200c0) \
    X(SnapshotBackground, 0x8065bcf0, 0x83e083cd) \
    X(PictureColor, 0x836ccecc, 0x83d7a59e) \
    X(PictureDepth, 0x836ccf08, 0x83d6d5e9) \
    X(PictureSpread, 0x836ccf40, 0x83d7bbf6) \
    X(PictureCopy, 0x836ccf94, 0x83cfc84b) \
    X(ReflectionColor, 0x8360b818, 0x83d2e380) \
    X(ReflectionDepth, 0x8360b864, 0x83def86b) \
    X(ReflectionBuffer, 0x8360ba6c, 0x83dd5655) \
    X(ReflectionReduce, 0x8360bd30, 0x83e1742b) \
    X(ReflectionBlur, 0x8360be78, 0x83d3aa7c) \
    X(SoftEdgeDepth, 0x80666ddc, 0x83d95617) \
    X(SceneColor, 0x80679464, 0x83caf210) \
    X(MotionBuffer, 0x80679994, 0x83def9f1) \
    X(DofBlur, 0x80280420, 0x83e3e9fd) \
    X(DofWeight, 0x80281738, 0x83e24629) \
    X(DofDepth, 0x80282074, 0x83d14766) \
    X(RadialBlur, 0x8361b838, 0x83d88a4d) \
    X(RadialBlurHalf, 0x8361b338, 0x83cfc9a5) \
    X(MotionBlur, 0x8357ab24, 0x83def61f) \
    X(Reprojection, 0x8065cc54, 0x83de1a6e) \
    X(ReprojectionDepth, 0x8065d078, 0x83d072c3) \
    X(BloomLevel0, 0x8026aea8, 0x83de2924) \
    X(BloomLevel1, 0x8026af00, 0x83de2924) \
    X(BloomLevel2, 0x8026af58, 0x83de2924) \
    X(BloomLevel3, 0x8026afa8, 0x83de2924) \
    X(BloomLevel4, 0x8026b000, 0x83de2924) \
    X(BloomStreakLevel0, 0x8026aea8, 0x83d14744) \
    X(BloomStreakLevel1, 0x8026af00, 0x83d14744) \
    X(BloomStreakLevel2, 0x8026af58, 0x83d14744) \
    X(BloomStreakLevel3, 0x8026afa8, 0x83d14744) \
    X(BloomStreakLevel4, 0x8026b000, 0x83d14744) \
    X(DofNearCoc0, 0x83515f04, 0x83dba377) \
    X(DofFarCoc0, 0x83515f38, 0x83d7b3e3) \
    X(DofCocMap0, 0x83515f78, 0x83ce3564) \
    X(DofNearCoc1, 0x83515fac, 0x83dba377) \
    X(DofFarCoc1, 0x83515fd8, 0x83d7b3e3) \
    X(DofCocMap1, 0x83516010, 0x83ce3564) \
    X(DofTiles, 0x835161f4, 0x83caebf1) \
    X(DofTilesVertical, 0x835160d0, 0x83caebf1) \
    X(DofTilesHorizontal, 0x83516150, 0x83caebf1) \
    X(PickColor, 0x83614290, 0x83d955c6) \
    X(ProbeInnerDepth, 0x802868fc, 0x83e15fc6) \
    X(ProbeOuterDepth, 0x80286950, 0x83e3d998) \
    X(ProbeInner, 0x802871e8, 0x83da0887) \
    X(ProbeOuter, 0x80287228, 0x83ce26b4) \
    X(ProbeMask, 0x80287858, 0x83caddb9) \
    X(BloomReduce, 0x8026f290, 0x83cfc482) \
    X(BloomBlur, 0x80267cd4, 0x83dc7cff) \
    X(CubeFaceColor, 0x8025ec88, 0x83caec7f) \
    X(CubeFaceDepth, 0x8025ebcc, 0x83d8894e) \
    X(CubeFaces0, 0x8353fd68, 0x83e16fe9) \
    X(CubeFaces1, 0x8353fd68, 0x83dae047) \
    X(CubeFaces2, 0x8353fd68, 0x83e3e978) \
    X(CubeFaces3, 0x8353fd68, 0x83cf02d9) \
    X(CubeBlur, 0x80275e1c, 0x83e31f09) \
    X(CubeBlurAgain, 0x80276168, 0x83e31f09) \
    X(CubeFilter, 0x8086e9b0, 0x83caec94) \
    X(CubeReduceLayers, 0x835403f0, 0x83d6151e) \
    X(CubeReduceFaces, 0x83540c68, 0x83dfc68c) \
    X(CubeReduce, 0x83540f24, 0x83dfc68c) \
    X(CubeCopyLevel, 0x8353fefc, 0x83d08100) \
    X(FogWaterDepth, 0x8028a8dc, 0x83caddca) \
    X(FogHalfDepth, 0x80289688, 0x83dd4119) \
    X(FluidDepth, 0x802ad108, 0x83cfb42a) \
    X(FogAfterWater, 0x8028b258, 0x83dc6b18) \
    X(FogBeforeWater, 0x8028b294, 0x83de1a0d) \
    X(LocalShadowDepth, 0x80264130, 0x83e15fea) \
    X(BloomStreakTarget, 0x8026e500, 0x83dae086) \
    X(BloomStreak, 0x8026e700, 0x83d8898d) \
    X(HalfColor, 0x802a37dc, 0x83dd5810) \
    X(AntiAliasingColor, 0x8027086c, 0x83cf08cc) \
    X(SunShadow, 0x80669534, 0x83caecf7) \
    X(SmaaComputeEdge, 0x80271cb4, 0x83cd6529) \
    X(SmaaComputeWeights, 0x80271cf4, 0x83def38d) \
    X(SmaaComputeList, 0x80271f2c, 0x83cca876) \
    X(SmaaEdge, 0x802720e4, 0x83cd6529) \
    X(SmaaWeights, 0x80272124, 0x83def38d) \
    X(SmaaStencil, 0x80272164, 0x83d0804c) \
    X(OcclusionDepth, 0x802ad7d8, 0x83d080b1) \
    X(OcclusionColor, 0x802ade54, 0x83def3e0) \
    X(CameraAlphaColor, 0x802920f8, 0x83d1c412) \
    X(MovieLuma, 0x83b822c4, 0x83cbe72f) \
    X(MovieChroma, 0x83b82304, 0x83cbe72f) \
    X(CameraAlphaDepth, 0x8029214c, 0x83cfb3fa) \
    X(DecalDepth, 0x8361f088, 0x83e24b03) \
    X(DecalTemporaryA, 0x8361f794, 0x83cbd976) \
    X(DecalTemporaryB, 0x8361f7c8, 0x83cd6bc3) \
    X(ScreenSpaceShadow, 0x806648a8, 0x83cef133) \
    X(Ssao, 0x80663cb4, 0x83dad1eb) \
    X(SsaoWorkA, 0x806600c8, 0x83e160b7) \
    X(SsaoWorkB, 0x80660118, 0x83e160b7) \
    X(SsaoWorkDepth, 0x80660188, 0x83d7a5ec) \
    X(ShadingRateImage, 0x8065f224, 0x83dd4150) \
    X(LightPrepass, 0x8065e288, 0x83d3a76b) \
    X(LightPrepassTemporary, 0x8065df5c, 0x83def50d) \
    X(LightPrepassHalfA, 0x8065e038, 0x83d147a6) \
    X(LightPrepassHalfB, 0x8065e0b4, 0x83d147a6) \
    X(ReducePrepass, 0x8027a45c, 0x83d943af) \
    X(BeforeWaterDepth, 0x80277ca4, 0x83cef113) \
    X(NavigationColor, 0x80278350, 0x83cd5740) \
    X(NavigationDepth, 0x8027839c, 0x83cd5750) \
    X(WaterVolumeMerge, 0x802997a4, 0x83dffef5) \
    X(WaterVolumeDepth, 0x8029998c, 0x83dc6c04) \
    X(WaterVolumeSurfaceDepth, 0x802999d4, 0x83dc6c0a) \
    X(WaterVolumeFrontInfo, 0x80299a1c, 0x83e311ab) \
    X(WaterVolumeFrontDepth, 0x80299a5c, 0x83e160c1) \
    X(WaterVolumeAddition, 0x80299aa8, 0x83e311be) \
    X(RadialBlurPicture, 0x80276368, 0x83d87806) \
    X(BilateralGrid, 0x802755b4, 0x83d0803e) \
    X(BilateralGridTemporary, 0x808bf76c, 0x83dba3ab) \
    X(SunShadowReduce, 0x83568428, 0x83cfc55e) \
    X(ShadowMask, 0x83626db8, 0x83d14db1) \
    X(StaticShadow, 0x809ecab4, 0x83d08688) \
    X(DebugColorCopy, 0x83572c90, 0x83cf68f7) \
    X(SunShadowVariance, 0x8353fd68, 0x83d14788) \
    X(SunShadowVarianceBlur, 0x835689d0, 0x83cbd4d4) \
    X(SsOcclusion, 0x80947508, 0x83dd579e) \
    X(SsOcclusionSearched, 0x80947550, 0x83cbd9ad) \
    X(SsOcclusionDepth, 0x80949a5c, 0x83da1bba) \
    X(SsOcclusionReducedDepth, 0x8362426c, 0x83da1bba) \
    X(SsOcclusionMask, 0x83624610, 0x83caedc3) \
    X(SsOcclusionBell, 0x809486f4, 0x83e09980) \
    X(SsOcclusionBlur, 0x83624eec, 0x83cd6c3c) \
    X(PauseTexture, 0x8006f470, 0x83ccad6f) \
    X(SmaaOutput, 0x80271648, 0x83d61485) \
    X(TerrainNormalMap, 0x809f26e4, 0x83d542a1) \
    X(SmaaTwoStep, 0x8027152c, 0x83d61468) \
    X(ColorCopyCapture, 0x806974d8, 0x83e3da1d) \
    X(FilterAATemp, 0x80a264e0, 0x83ccaeb4) \
    X(FilterAALuma, 0x80a2709c, 0x83d6e85e) \
    X(FilterAAReduce, 0x8360f628, 0x83cfc482) \
    X(TerrainPolish, 0x80d7e48c, 0x83d7c792) \
    X(LineMapStencil, 0x8360fe0c, 0x83ce3b6d) \
    X(LineMapStencilLines, 0x8360fe6c, 0x83d88e21) \
    X(LineMapComputeLines, 0x83610040, 0x83d88e21) \
    X(LineMapEdgeStorage, 0x83610098, 0x83caf0a9) \
    X(LineMapLines, 0x83610258, 0x83d88e21) \
    X(LineMapWeights, 0x83610980, 0x83ccaec0) \
    X(LineMapScreen, 0x83611214, 0x83e17464) \
    X(LineMapLuma, 0x83611960, 0x83d6e85e) \
    X(SkyBakeIrradiance, 0x8351959c, 0x83d614a1) \
    X(SkyBakeRayleigh, 0x835195e0, 0x83d146c9) \
    X(SkyBakeMie, 0x83519618, 0x83e31ec8) \
    X(SkyBakeDeltaJ, 0x83519654, 0x83d7b4a0) \
    X(MaterialIdDepth, 0x835b43a8, 0x83f4b2d0) \
    X(MaterialIdDepthPreOpa, 0x835b43a8, 0x83f4b2db) \
    X(MaterialIdDepthPreXlu, 0x835b43a8, 0x83f4b2ee) \
    X(MaterialIdDepthUser, 0x835b43a8, 0x83f4b301) \
    X(VolumeMaskLayer, 0x834c2200, 0x83e16e2e) \
    X(VolumeMaskDepth, 0x834c22c0, 0x83d1449b) \
    X(VolumeMaskShadow, 0x834c23a4, 0x83d53f12) \
    X(VolumeMaskTempDepth, 0x834c2b6c, 0x83def18c) \
    X(VolumeMaskBlurTemp, 0x834c45a8, 0x83def18c) \
    X(VolumeMaskTempShadow, 0x834c31ac, 0x83e31c5d)
static const struct { uint64_t lr, name; } s_texture_places[] = {
#define TEXTURE_PLACE(id, lr, name) {lr, name},
    SPINE_TEXTURE_PLACES(TEXTURE_PLACE)
#undef TEXTURE_PLACE
};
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
    {
        static OunceTexturePlace resolved[sizeof s_texture_places / sizeof *s_texture_places];
        for (size_t i = 0; i < sizeof s_texture_places / sizeof *s_texture_places; i++) {
            resolved[i].lr = s_texture_places[i].lr;
            resolved[i].name = (const char *)(uintptr_t)hos_img_addr(s_texture_places[i].name);
        }
        ounce_set_texture_places(resolved, (uint32_t)(sizeof resolved / sizeof *resolved));
    }
    hr_host_spine_setup(&a);
    hos_log("frame spine: on");
}

PATCH_FUNC(0x812abd60, word(0xd503237f), body(0xf8b3090607d1df3e), aapcs, w0, vfx_system_entry_resource, as(x0, system), as(x1, data),
           as(w2, id), as(x3, name), as(x4, name_len), as(x5, user_data)) {
    return (uint32_t)hr_host_spine_vfx_system_entry_resource(GP(system), GP(data), id, name ? GP(name) : NULL, name_len,
                                                             user_data);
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
