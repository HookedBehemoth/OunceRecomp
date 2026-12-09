/* Game patch: the translated frame (docs/graphics/seam/frame-spine.md). Each function below runs libs' code
   (hrhost) instead of the game's, on the game's objects and threads; the NVN calls it makes go to the renderer's functions,
   as the game's do, and what is not translated yet runs in the game (engine_CallList.h) */
#include <stdio.h>
#include <string.h>
#include "hos.h"
#include "image_symbols.h"
#include "os.h"
#include "patches.h"
#include "nvn_pool_role.h"
#include "renderer.h"
#include "settings.h"
#include "ounce/ounce_TexturePlaces.h"
#include "../../../hrhost/hr_host.h"
#include "../../../libs/include/engine/engine_CallList.h"
#include "../../../libs/include/nvn/nvn_ProcList.h"

uint64_t nvn_native_proc(const char *name);   /* nvn_native.c */
void eng_jobs_set_view(uint64_t view);        /* eng_jobs.c */
uint64_t hos_tls_value(uint32_t slot);        /* hos_thread.c */

/* ---- NVN: a proc of nvn_native.c is a host function that takes its arguments in a register block: no game code is in
   between */
static uint64_t call_host(void (*f)(Ctx *), const uint64_t *args, size_t count) {
    Ctx c;
    memset(&c, 0, sizeof c);
    for (size_t i = 0; i < count; i++) c.x[i] = args[i];
    f(&c);
    return c.x[0];
}
static uint64_t call_nvn(uint64_t *proc, const char *name, const uint64_t *args, size_t count) {
    uint64_t p = __atomic_load_n(proc, __ATOMIC_RELAXED);
    if (!p) __atomic_store_n(proc, p = nvn_native_proc(name), __ATOMIC_RELAXED);
    return call_host((A64Fn)(uintptr_t)p, args, count);
}
#define ARG(a) (uint64_t)(uintptr_t)(a)
#define ARGS_1(a) ARG(a)
#define ARGS_2(a, ...) ARG(a), ARGS_1(__VA_ARGS__)
#define ARGS_3(a, ...) ARG(a), ARGS_2(__VA_ARGS__)
#define ARGS_4(a, ...) ARG(a), ARGS_3(__VA_ARGS__)
#define ARGS_5(a, ...) ARG(a), ARGS_4(__VA_ARGS__)
#define ARGS_6(a, ...) ARG(a), ARGS_5(__VA_ARGS__)
#define ARGS_7(a, ...) ARG(a), ARGS_6(__VA_ARGS__)
#define ARGS_8(a, ...) ARG(a), ARGS_7(__VA_ARGS__)
#define ARGS_N(_1, _2, _3, _4, _5, _6, _7, _8, n, ...) ARGS_##n
#define ARGS(...) ARGS_N(__VA_ARGS__, 8, 7, 6, 5, 4, 3, 2, 1)(__VA_ARGS__)
#define NVN_STUB(result, name, parameters, ...)                                                              \
    result hr_nvn_##name parameters {                                                                        \
        static uint64_t proc;                                                                                \
        const uint64_t args[] = {ARGS(__VA_ARGS__)};                                 \
        return (result)call_nvn(&proc, "nvn" #name, args, sizeof args / sizeof *args);                       \
    }
NVN_PROC_LIST(NVN_STUB)
static void call_nvn_floats(uint64_t *proc, const char *name, void *cmd, const float *values, size_t count) {
    uint64_t p = __atomic_load_n(proc, __ATOMIC_RELAXED);
    if (!p) __atomic_store_n(proc, p = nvn_native_proc(name), __ATOMIC_RELAXED);
    Ctx c;
    memset(&c, 0, sizeof c);
    c.x[0] = ARG(cmd);
    for (size_t i = 0; i < count; i++) memcpy(c.vreg[i], &values[i], sizeof values[i]);
    ((A64Fn)(uintptr_t)p)(&c);
}
static void call_nvn_mixed(uint64_t *proc, const char *name, const uint64_t *args, size_t count, const float *values,
                           size_t value_count) {
    uint64_t p = __atomic_load_n(proc, __ATOMIC_RELAXED);
    if (!p) __atomic_store_n(proc, p = nvn_native_proc(name), __ATOMIC_RELAXED);
    Ctx c;
    memset(&c, 0, sizeof c);
    for (size_t i = 0; i < count; i++) c.x[i] = args[i];
    for (size_t i = 0; i < value_count; i++) memcpy(c.vreg[i], &values[i], sizeof values[i]);
    ((A64Fn)(uintptr_t)p)(&c);
}
#define NVN_FLOAT_STUB(name, parameters, cmd, ...)                                                           \
    void hr_nvn_##name parameters {                                                                          \
        static uint64_t proc;                                                                                \
        const float values[] = {__VA_ARGS__};                                                                \
        call_nvn_floats(&proc, "nvn" #name, cmd, values, sizeof values / sizeof *values);                    \
    }
NVN_FLOAT_PROC_LIST(NVN_FLOAT_STUB)
#define FLOATS(...) {__VA_ARGS__}
#define NVN_MIXED_STUB(name, parameters, cmd, floats, ...)                                                   \
    void hr_nvn_##name parameters {                                                                          \
        static uint64_t proc;                                                                                \
        const uint64_t args[] = {ARG(cmd), ARGS(__VA_ARGS__)};                                         \
        const float values[] = FLOATS floats;                                                                \
        call_nvn_mixed(&proc, "nvn" #name, args, sizeof args / sizeof *args, values, sizeof values / sizeof *values); \
    }
NVN_MIXED_PROC_LIST(NVN_MIXED_STUB)

/* ---- the game's functions that are not translated yet */
GUEST_FN(0x8022d9c0, w0, gamedata_get_bool, as(x0, const void *, table), as(x1, uint8_t *, out), as(w2, uint32_t, hash));
GUEST_FN(0x803e2a60, x0, f_803e2a60);
GUEST_FN(0x802d4280, x0, f_802d4280, as(x0, const uint64_t *, name));
uint32_t hr_engine_game_data_bool(const void *table, uint8_t *out, uint32_t hash) { return gamedata_get_bool(table, out, hash); }
/* (the resource with the fallback of a foliage value) */
const void *hr_engine_wm_global_param(void) {
    const uint64_t name = f_803e2a60();
    const uint64_t found = f_802d4280(&name);
    return found ? GP(found) : NULL;
}
GUEST_FN(0x82e39e40, none, grass_cut_owner_event, as(x0, void *, owner));
void hr_engine_grass_cut_owner_tell(void *owner) { grass_cut_owner_event(owner); }
GUEST_FN(0x8025b910, x0, sead_persp_proj_inline_a, as(x0, void *, projection));
const void *hr_engine_projection_matrix(void *projection) { return (const void *)(uintptr_t)sead_persp_proj_inline_a(projection); }
GUEST_FN(0x836144b0, x0, debug_clear_color_bytes, as(x0, void *, debug));
const uint8_t *hr_engine_debug_clear_color(void *debug) { return (const uint8_t *)GP(debug_clear_color_bytes(debug)); }
GUEST_FN(0x802eacc0, none, sead_method_tree_call, as(x0, void *, node));
void hr_engine_sead_method_tree_call(void *node) { sead_method_tree_call(node); }
GUEST_FN(0x83539990, none, gfx_immediate_wait, as(x0, void *, list));
void hr_engine_gfx_immediate_wait(void *list) { gfx_immediate_wait(list); }
GUEST_FN(0x8005ebe0, x0, heap_alloc_ptr, as(x0, uint64_t, size), as(x1, void *, heap), as(w2, int32_t, align));
void *hr_engine_heap_alloc(uint64_t size, void *heap, int32_t align) { return (void *)(uintptr_t)heap_alloc_ptr(size, heap, align); }
/* (a link's proc with its use count raised: {proc, counted} through x8) */
GUEST_FN(0x80399ca0, none, proc_link_use, as(x8, void *, out), as(x0, const void *, link));
void hr_engine_proc_link_use(void *out, const void *link) { proc_link_use(out, link); }


/* ---- the game's virtual functions (code: the pointer from the object's table, a host function) */
GUEST_FN_PTR(p_delegate_invoke, none, as(x0, const void *, delegate), as(x1, const void *, argument));
#define CODE(p) ((uint64_t)(uintptr_t)(p))
uint32_t hr_host_is_depth_of_field_wanted(void) { return setting_bool(SET_DEPTH_OF_FIELD) ? 1 : 0; }
uint32_t hr_host_is_bloom_wanted(void) { return setting_bool(SET_BLOOM) ? 1 : 0; }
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
float hr_host_sun_shadow_scale(void) { return oot_sun_shadow_scale(); }
void hr_engine_delegate_invoke(void *code, const void *delegate, const void *argument) { p_delegate_invoke(CODE(code), delegate, argument); }
/* (while libs' version is compared, the game's has updated the object already) */
/* (while libs' version is compared, the game's has told the listener already) */

/* ---- the operating system, and the renderer */
/* (the SDK's waits for a value: the game's threads wait with the same) */
GUEST_FN(0x85786980, x0, std_libcpp_atomic_monitor, as(x0, const void *, value));
GUEST_FN(0x857869d0, none, std_libcpp_atomic_wait, as(x0, const void *, value), as(x1, uint64_t, monitor));
GUEST_FN(0x85786920, none, std_cxx_atomic_notify_all, as(x0, const void *, value));
uint64_t hr_host_atomic_monitor(const void *value) { return std_libcpp_atomic_monitor(value); }
void hr_host_atomic_wait(const void *value, uint64_t monitor) { std_libcpp_atomic_wait(value, monitor); }
void hr_host_atomic_notify_all(const void *value) { std_cxx_atomic_notify_all(value); }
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
    X(SmaaTwoStep, 0x8027152c, 0x83d61468)
static const struct { uint64_t lr, name; } s_texture_places[] = {
#define TEXTURE_PLACE(id, lr, name) {lr, name},
    SPINE_TEXTURE_PLACES(TEXTURE_PLACE)
#undef TEXTURE_PLACE
};
uint32_t hr_host_local_shadow_rounding(void) { return (uint32_t)setting_int(SET_RT_QUANT); }
float hr_host_local_shadow_scale(void) { return oot_local_shadow_scale(); }
/* (a patch's calls by libs: the first one logged, then every 100th with debug.logpatch) */
static int spine_log_counts(void) {
    static int on = -1;
    if (on < 0) on = hos_log_switch(SET_DBG_LOGPATCH);
    return on;
}
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 100 == 1 && (k == 1 || spine_log_counts())) hos_log("frame spine: %s: %d calls by libs", what, k);
}
void hr_engine_fatal(const char *message) { hos_fatal(NULL, "frame spine: %s", message); }

/* (the same, for the module: hr_host.h HR_HOST_EXE_IMPORTS) */
void hr_host_fatal(const char *message) { hr_engine_fatal(message); }
uint32_t hr_host_worker_index(void) { return hr_engine_worker_index(); }

struct spine_addresses { void *image_begin, *image_end, *shadow_bias, *debug_shape_draw, *vfx_bind_function, *scene_prepare, *scene_before_water, *scene_phase, *scene_end, *scene_color_copy, *static_shadow_bias, *pCascadeJobCall, *pObserverNothing, *pVfxNothingA, *pVfxNothingB, *pDirectCameraUpdate, *pNotBoundA, *pNotBoundB, *pNotBoundC, *pStubShapeCount, *pStubBlendDraw, *pStubNothingA, *pStubNothingB, *pStubNothingC, *pStubNothingD, *pGfxShaderBinaryPoolInit, *pGfxShaderInitialize, *pGfxShaderFinalize, *pVfxTextureInit, *pVfxTextureViewInfoDefault, *pVfxTextureViewInit, *pVfxTextureFinalize, *pVfxTextureViewFinalize, *pProcLinkCopy, *pProcLinkAcquire, *pProcLinkRelease, *pAnimationName, *pMatrixSlerp, *pFrameHeapCreate, *pQueryContextInit, *pQueryContextEnd, *pEmissionRayCast, *pXLinkEmit, *pEffectModelRequest, *pEffectModelCreate, *pEffectModelRelease; };

/* ---- the patches inside functions that libs replaces: they do not run (logged once at start) */
static const struct { uint32_t first, count; const char *name; } s_replaced[] = {   /* (count: its instructions) */
    {0x802f3ae0, 351, "the 2D layouts' draw"}, {0x81557ca0, 104, "ui_layer_draw"}, {0x81557e40, 339, "a layout's walk"}, {0x81558540, 178, "a layout's targets"},
    {0x81558810, 311, "a pane's draw"}, {0x81550720, 147, "ui_picture_draw"}, {0x8155cd80, 162, "ui_text_draw"}, {0x8154ee50, 86, "ui_capture_draw"},
    {0x807cd380, 150, "layer_lists_call"}, {0x8006cd60, 1275, "layer_list_record_post"}, {0x8006e160, 515, "layer_item_step"},
    {0x8006fe10, 77, "layer_step_kind0"},  {0x806dc280, 57, "layer_step_kind1"},         {0x80084de0, 6516, "render_job_record"},
    {0x8006f9c0, 127, "layer_decals_static_shadow"}, {0x80681320, 2206, "pass_draw_inline"}, {0x806688c0, 445, "pass_job_caller"}, {0x8028a2a0, 338, "pass_key_draw"}, {0x8008fc00, 5733, "draw_material_bind"},
    {0x8008f8e0, 198, "draw_shape"}, {0x800955a0, 3752, "draw_occlusion_gated_b"}, {0x802798a0, 162, "the owner items' draw"}, {0x808a3050, 1205, "ubo_env_block_write"},
    {0x80293f10, 491, "exposure_pass_sum_a"}, {0x80294720, 567, "exposure_pass_sum_b"}, {0x802b69c0, 940, "exposure_pass_sum_c"},
    {0x80288be0, 75, "pass_env_cube_capture_gate"}, {0x80288d10, 79, "pass_env_cube_capture"}, {0x80288e50, 248, "pass_env_cube_capture_face"}, {0x80664d00, 244, "pass_compute_242"}, {0x80295f30, 388, "view_frustum_cluster_dispatch"}, {0x8025fee0, 1804, "pass_env_cubemap"}, {0x80291ab0, 106, "exposure_record_pass"}, {0x802952b0, 231, "env_cube_exposure_pass"}, {0x80295060, 147, "pass_env_cube_compute"},
    {0x80658660, 2655, "light_visibility_pass"},
    {0x80290f20, 91, "cull_pass_calls_a"}, {0x82c21140, 41, "cull_pass_calls_a_scene"}, {0x808832f0, 60, "cull_pass_vegetation"}, {0x80583d90, 55, "cull_pass_calls_c"},
    {0x80582be0, 354, "cull_grass_cut_dispatch"}, {0x80583e70, 663, "cull_dispatch_lists"}, {0x808833e0, 1418, "vegetation_mesh_placement"},
    {0x82c222a0, 350, "vegetation_draw_list_dispatch"}, {0x82c22820, 177, "vegetation_grid_draw_list_dispatch"}, {0x80583170, 774, "cull_ubo_bind_named"},
    {0x805848d0, 1239, "cull_header_bind_named"}, {0x80585c40, 1248, "cull_list_bind_named"}, {0x802ad740, 502, "pass_occlusion_depth"}, {0x80684a10, 64, "the occlusion queries' callback"},
    {0x80684b20, 960, "the occlusion queries' draw"}, {0x80291fc0, 969, "pass_camera_alpha"}, {0x80292ef0, 165, "camera_alpha_depth_draw"},
    {0x8043f6a0, 172, "camera_alpha_colour_draw"}, {0x8043f950, 1370, "camera_alpha_item_draw"}, {0x802910a0, 489, "pass_vegetation_compute"}, {0x802a1ab0, 748, "pass_sky_lut"},
    {0x802a41f0, 260, "the sky tables' target"}, {0x802ab030, 420, "sampled_view_draw"}, {0x8361ef90, 145, "pass_decal_ao"}, {0x8361f5e0, 442, "the decals' layer draw"},
    {0x80666d20, 952, "pass_soft_edge_depth"}, {0x8067d890, 485, "pass_occlusion_grid_gather"}, {0x80364080, 649, "cull_gpu_dispatch"},
    {0x806650d0, 499, "frame_compute_list_begin"}, {0x802a46e0, 114, "draw_viewport_scissor"}, {0x8005ed00, 3967, "dta_alloc"},
    {0x80667d20, 404, "system_texture_table_write"}, {0x802640a0, 707, "pass_local_shadow_depth"}, {0x80669460, 334, "pass_sun_shadow_alloc"}, {0x80ea2450, 54, "pass_sun_shadow_quality_init"}, {0x80825aa0, 713, "dynres_config_update"},
    {0x80ea2f30, 104, "display_base_resolution"}, {0x831f41d0, 81, "dynres_fixed_flag"}, {0x831f3200, 1010, "scene_resolution_update"}, {0x806702e0, 341, "display_scale_mode_select"}, {0x806668b0, 282, "frame_list_end_submit"}, {0x80665980, 970, "frame_head_begin"}, {0x834c0540, 70, "holder_submit"}, {0x8007de00, 251, "job_gpu_sync"}, {0x83539880, 68, "layer_lists_submit"}, {0x80527f00, 306, "frame_submit_queues"}, {0x8114c5e0, 23, "display_frame_max_size"},
    {0x8027e6c0, 93, "pass_bloom_stage"}, {0x8027f550, 99, "pass_dof_stage"},
    {0x80664830, 306, "pass_screen_space_shadow"},
    {0x8065e9a0, 506, "screen_space_shadow_dispatch"},
    {0x80663c20, 183, "pass_ssao"},
    {0x80660010, 96, "pass_ssao_work"},
    {0x802a0590, 1136, "pass_ssao_chain"},
    {0x8065f190, 317, "pass_shading_rate_image"},
    {0x8065dca0, 82, "pass_shadow_prepass_light"},
    {0x8065ddf0, 226, "pass_shadow_prepass_temp"},
    {0x8065e180, 519, "pass_shadow_prepass"},
    {0x8067e030, 200, "depth_buffer_effects_end"},
    {0x80101ec0, 3015, "sysbind_system"}, {0x8027c9e0, 245, "draw_method_dispatch"}, {0x8027ce80, 111, "vfx_draw_list_build"}, {0x8027c880, 85, "vfx_draw_method"}, {0x81270d60, 156, "vfx_draw"},
    {0x81261320, 165, "vfx_emitter_draw"}, {0x81291e00, 177, "vfx_particle_renderer_inst_draw"}, {0x805e5a30, 102, "vfx_renderer_draw_setup"}, {0x812902e0, 146, "vfx_particle_renderer_draw"}, {0x81269c40, 71, "vfx_compute_program_bind"}, {0x80105170, 827, "f_80105170"},
    {0x81270c20, 73, "vfx_set_write"}, {0x81260600, 620, "vfx_particle_stream_write"}, {0x81299720, 172, "f_81299720"}, {0x812a3dc0, 90, "f_812a3dc0"}, {0x812a87c0, 90, "f_812a87c0"},
    {0x802740c0, 715, "pass_vrs_bilateral"}, {0x802757d0, 219, "pass_vrs_bilateral's draw"}, {0x80274bf0, 148, "the closest surfaces' end"}, {0x80274e40, 151, "the texture part's end"}, {0x802750a0, 268, "the texture part's mask's end"},
    {0x80271420, 99, "ndsr_stage_pass"}, {0x83518ac0, 13, "ndsr_stage_pass_scaled"}, {0x802715b0, 300, "pass_smaa_output"},
};
static const struct { uint32_t pc; const char *caller; } s_called_by_hand[] = {
    {0x80085334, "name_job_list"}, {0x8006d250, "name_layer_list"}, {0x800855a8, "libs' BindInheritedStorages"},
    {0x80670308, "libs' DisplaySettings"}, {0x806705f8, "libs' DisplaySettings"}, {0x8114c604, "libs' DisplaySettings"},
    {0x831f3fec, "libs' ApplyScale"}, {0x831f3efc, "libs' ChooseScale"}, {0x831f3f08, "libs' ChooseScale"}, {0x831f3200, "diagnosis only"},
    {0x80ea2f94, "libs' GetDisplaySize"}, {0x80ea2fa4, "libs' GetDisplaySize"}, {0x80ea2ffc, "libs' SetBaseResolution"},
    {0x80ea303c, "libs' SetBaseResolution"}, {0x80ea3044, "libs' SetBaseResolution"},
    {0x80665578, "name_compute_list"}, {0x806675d8, "the barriers"}, {0x802a4824, "adjust_viewport"},
    {0x8005fb74, "libs' DynamicTexturePlaces"}, {0x80061814, "libs' DynamicTexturePlaces"}, {0x8005f724, "dta_pool_record_create (pools.c's role there)"},
    {0x80264128, "libs' GetTextureSize (gsys_LocalShadowMap.cpp)"}, {0x802640a0, "libs' GetTextureSize (gsys_LocalShadowMap.cpp)"},
    {0x80669460, "libs' SunShadowQuality"}, {0x80ea2508, "libs' SunShadowQuality"}, {0x80825bcc, "libs' ResolutionControl"}, {0x80826420, "libs' ResolutionControl"}, {0x8027176c, "upscale"}, {0x80271448, "libs' SmaaRenderer::DrawTo"}, {0x83518ad8, "libs' SmaaRenderer::DrawTo"}, {0x80101ec0, "libs' BindInheritedStorages"}, {0x8027e6dc, "is_bloom_wanted"}, {0x8027f578, "is_depth_of_field_wanted"},
};
extern const char __start_hos_patch[], __stop_hos_patch[];   /* (patch.h: the declarations' text, one string each) */
static void log_lost_patches(void) {
    for (const char *p = __start_hos_patch; p < __stop_hos_patch; p += strlen(p) + 1) {
        unsigned pc;
        if (!strncmp(p, "PATCH_FUNC", 10) || sscanf(p, "PATCH_%*[A-Z_](%x", &pc) != 1) continue;
        for (size_t i = 0; i < sizeof s_replaced / sizeof *s_replaced; i++) {
            if (pc - s_replaced[i].first >= 4 * s_replaced[i].count) continue;
            const char *caller = NULL;
            for (size_t k = 0; k < sizeof s_called_by_hand / sizeof *s_called_by_hand; k++)
                if (s_called_by_hand[k].pc == pc) caller = s_called_by_hand[k].caller;
            hos_log("frame spine: patch %.90s is inside %s: %s%s", p, s_replaced[i].name,
                    caller ? "libs calls it by hand, " : "LOST, it does not run", caller ? caller : "");
        }
    }
}

void frame_spine_init(void) {
    static spine_addresses a;
    a.image_begin = IMG_PTR(hos_image_base), a.image_end = IMG_PTR(hos_image_end), a.shadow_bias = (void *)CODE_PTR(f_draw_bias_per_shape), a.debug_shape_draw = (void *)CODE_PTR(f_debug_shape_draw), a.vfx_bind_function = (void *)CODE_PTR(f_vfx_gsys_bind), a.static_shadow_bias = (void *)CODE_PTR(f_static_shadow_bias);
    a.scene_prepare = (void *)CODE_PTR(f_pass_vegetation_compute), a.scene_before_water = (void *)CODE_PTR(f_pass_water_depth_copy), a.scene_phase = (void *)CODE_PTR(f_pass_scene_pipeline_entry), a.scene_end = (void *)CODE_PTR(f_pass_vrs_bilateral), a.scene_color_copy = (void *)CODE_PTR(f_pass_copy_color_buffer);
    a.pCascadeJobCall = (void *)CODE_PTR(f_sun_shadow_cascade_job_call);
    a.pObserverNothing = (void *)CODE_PTR(f_observer_nothing);
    a.pVfxNothingA = (void *)CODE_PTR(f_vfx_nothing_a);
    a.pVfxNothingB = (void *)CODE_PTR(f_vfx_nothing_b);
    a.pDirectCameraUpdate = (void *)CODE_PTR(f_cascade_camera_update);
    a.pNotBoundA = (void *)CODE_PTR(f_not_bound_a);
    a.pNotBoundB = (void *)CODE_PTR(f_not_bound_b);
    a.pNotBoundC = (void *)CODE_PTR(f_not_bound_c);
    a.pStubShapeCount = (void *)CODE_PTR(f_stub_shape_count);
    a.pStubBlendDraw = (void *)CODE_PTR(f_stub_blend_draw);
    a.pStubNothingA = (void *)CODE_PTR(f_stub_nothing_a);
    a.pStubNothingB = (void *)CODE_PTR(f_stub_nothing_b);
    a.pStubNothingC = (void *)CODE_PTR(f_stub_nothing_c);
    a.pStubNothingD = (void *)CODE_PTR(f_stub_nothing_d);
    a.pGfxShaderBinaryPoolInit = (void *)CODE_PTR(f_gfx_shader_binary_pool_init);
    a.pGfxShaderInitialize = (void *)CODE_PTR(f_gfx_shader_initialize);
    a.pGfxShaderFinalize = (void *)CODE_PTR(f_gfx_shader_finalize);
    a.pVfxTextureInit = (void *)CODE_PTR(f_gfx_texture_initialize);
    a.pVfxTextureViewInfoDefault = (void *)CODE_PTR(f_texview_info_default);
    a.pVfxTextureViewInit = (void *)CODE_PTR(f_gfx_texture_view_initialize);
    a.pVfxTextureFinalize = (void *)CODE_PTR(f_texdata_finalize_texture);
    a.pVfxTextureViewFinalize = (void *)CODE_PTR(f_texdata_finalize_view);
    a.pProcLinkCopy = (void *)CODE_PTR(f_event_copy_link);
    a.pProcLinkAcquire = (void *)CODE_PTR(f_event_acquire_link);
    a.pProcLinkRelease = (void *)CODE_PTR(f_event_release_link);
    a.pAnimationName = (void *)CODE_PTR(f_vfx_blur_animation_name);
    a.pMatrixSlerp = (void *)CODE_PTR(f_math_matrix34_slerp);
    a.pFrameHeapCreate = (void *)CODE_PTR(f_frame_heap_create);
    a.pQueryContextInit = (void *)CODE_PTR(f_shape_query_context_init);
    a.pQueryContextEnd = (void *)CODE_PTR(f_shape_query_context_end);
    a.pEmissionRayCast = (void *)CODE_PTR(f_vfx_emission_ray_cast);
    a.pXLinkEmit = (void *)CODE_PTR(f_xlink_emit_event);
    a.pEffectModelRequest = (void *)CODE_PTR(f_res_effect_model_request);
    a.pEffectModelCreate = (void *)CODE_PTR(f_model_effect_model_create);
    a.pEffectModelRelease = (void *)CODE_PTR(f_model_effect_model_release);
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
    log_lost_patches();
    hos_log("frame spine: on");
}

PATCH_FUNC(0x802711b0, word(0xd503237f), body(0xe208644bfd807afe), aapcs, none, ndsr_layer_draw,
           as(x0, layer), as(x1, holder), as(x2, target)) {
    static volatile int32_t n;
    count_call(&n, "ndsr_layer_draw");
    hr_host_spine_smaa_layer(GP(layer), GP(holder), GP(target));
}
PATCH_FUNC(0x81291e00, word(0xd503237f), body(0xa41a370c7a199691), aapcs, w0, vfx_particle_draw, as(x0, renderer), as(x1, command), as(x2, info)) {
    static volatile int32_t n;
    count_call(&n, "vfx_particle_draw");
    return hr_host_spine_vfx_particle_draw(GP(renderer), GP(command), GP(info));
}
PATCH_FUNC(0x805e5a30, word(0xb940a848), body(0x15669928f27c9d15), aapcs, w0, vfx_renderer_setup, as(x0, command), as(x1, renderer), as(x2, info)) {
    static volatile int32_t n;
    count_call(&n, "vfx_renderer_setup");
    return hr_host_spine_vfx_renderer_setup(GP(renderer), GP(command), GP(info));
}
/* (libs' own draws bind without it: for the game's callers) */
PATCH_FUNC(0x80101ec0, word(0xd503237f), body(0xdc8f8fc8c6320e7d), aapcs, none, sysbind_system, as(x0, camera)) {
    static volatile int32_t n;
    count_call(&n, "sysbind_system");
    hr_host_spine_vfx_system_bind(GP(camera));
}
PATCH_FUNC(0x802650f0, word(0x39406008), body(0x93afb9986c068097), aapcs, none, pass_ui_layer_b, as(x0, step)) {
    static volatile int32_t n;
    count_call(&n, "pass_ui_layer_b");
    hr_host_spine_layer_target_begin(GP(step));
}
PATCH_FUNC(0x802abe30, word(0x3941b408), body(0xf34211161d4277bf), aapcs, none, pass_copy_aa,
           as(x0, pass), as(x1, holder), as(x2, input)) {
    static volatile int32_t n;
    count_call(&n, "pass_copy_aa");
    hr_host_spine_tone_mapping(GP(pass), GP(holder), GP(input));
}
PATCH_FUNC(0x8027c330, word(0xd503237f), body(0x93aac19729585dd9), aapcs, none, vfx_scene_method, as(x0, view), as(x1, holder), as(x2, views), as(w3, method), as(w4, variation), as(x5, unk5), as(x6, context), as(w7, kind)) {
    static volatile int32_t n;
    count_call(&n, "vfx_scene_method");
    hr_host_spine_vfx_scene_method(GP(view), GP(holder), GP(views), method, variation, context ? GP(context) : NULL, kind);
}
extern uint32_t determinism_eset_seed(uint64_t eset, uint64_t res, uint32_t drawn);
PATCH_FUNC(0x81270220, word(0xf941b808), body(0xefee2123a747d7b0), aapcs, none, vfx_eset_destroy, as(x0, set), as(x1, info)) {
    hr_host_spine_vfx_eset_destroy(GP(set), GP(info));
}
PATCH_FUNC(0x807642a0, word(0xd503237f), body(0xaf54abda97b392c3), aapcs, none, vfx_system_swap, as(x0, system)) {
    hr_host_spine_vfx_system_swap(GP(system));
}
PATCH_FUNC(0x812abd60, word(0xd503237f), body(0xf8b3090607d1df3e), aapcs, w0, vfx_system_entry_resource, as(x0, system), as(x1, data),
           as(w2, id), as(x3, name), as(x4, name_len), as(x5, user_data)) {
    nvn_pool_role_begin(NVN_POOL_ROLE_SHARED, "vfx_system_entry_resource");
    uint32_t r = (uint32_t)hr_host_spine_vfx_system_entry_resource(GP(system), GP(data), id, name ? GP(name) : NULL, name_len,
                                                             user_data);
    nvn_pool_role_end();
    return r;
}
PATCH_FUNC(0x812ac160, word(0xd503237f), body(0xd7db5aa710cdf1de), aapcs, none, vfx_system_clear_resource, as(x0, system), as(w1, id),
           as(x2, user_data)) {
    hr_host_spine_vfx_system_clear_resource(GP(system), id, user_data);
}
PATCH_FUNC(0x81236160, word(0xd503237f), body(0x170edbcdf7c65c90), aapcs, w0, vfx_system_init, as(x0, system), as(x1, device), as(x2, heap),
           as(x3, set_heap), as(x4, calc_resource), as(x5, info), as(x6, name), as(x7, name_len)) {
    static volatile int32_t n;
    count_call(&n, "vfx_system_init");
    return (uint32_t)hr_host_spine_vfx_system_init(GP(system), GP(device), GP(heap), GP(set_heap), GP(calc_resource), GP(info),
                                                   GP(name), name_len);
}
PATCH_FUNC(0x80f6bcb0, word(0xd503237f), body(0xabb831dd86407219), aapcs, w0, vfx_runtime_mgr_init, as(x0, mgr), as(x1, info)) {
    static volatile int32_t n;
    count_call(&n, "vfx_runtime_mgr_init");
    return (uint32_t)hr_host_spine_vfx_runtime_mgr_init(GP(mgr), GP(info));
}
/* gsys' callback registration (f_8087a760): the host takes the objects over and builds the system's lists */
PATCH_FUNC(0x8087a760, word(0xd503237f), body(0x6e20b53be36dc43f), aapcs, none, vfx_system_register_callbacks,
           as(x0, system), as(x1, objects), as(x2, count)) {
    hr_host_spine_vfx_system_register_callbacks(GP(system), GP(objects), count);
}

PATCH_FUNC(0x812772a0, word(0xd503237f), body(0xd80f93084239696e), aapcs, none, vfx_runtime_mgr_set_factory, as(x0, mgr),
           as(x1, factory)) {
    hr_host_spine_vfx_runtime_mgr_set_factory(GP(mgr), GP(factory));
}
PATCH_FUNC(0x812ac220, word(0xd503237f), body(0x76017971aaefbcba), aapcs, none, vfx_system_eset_create_id, as(x0, system), as(w1, res_id),
           as(w2, set_id), as(w3, group), as(x4, user_data), as(x8, out)) {
    hr_host_spine_vfx_system_eset_create_id(GP(system), res_id, set_id, group, user_data, GP(out));
}
PATCH_FUNC(0x8027c9e0, word(0xd503237f), body(0x5fa5e2aad756d3ba), aapcs, none, vfx_draw_method_dispatch, as(x0, mgr), as(x1, gfx),
           as(x2, groups), as(w3, group_count), as(w4, method_mask), as(x5, cb), as(w6, include_last)) {
    hr_host_spine_vfx_draw_method_dispatch(GP(mgr), GP(gfx), GP(groups), group_count, method_mask, GP(cb), include_last);
}
PATCH_FUNC(0x8007f340, word(0xd503237f), body(0xc2d32f517cb449cc), aapcs, none, vfx_calc_job, as(x0, system), as(s0, step),
           as(x1, eset), as(x2, group_mask), as(w3, core)) {
    hr_host_spine_vfx_calc_job(GP(system), step, GP(eset), group_mask, core);
}
PATCH_FUNC(0x812902e0, word(0xd503237f), body(0xb16f98a24363de61), aapcs, none, vfx_particle_renderer_draw, as(x0, resource),
           as(x1, cmd), as(x2, renderer), as(x3, info)) {
    hr_host_spine_vfx_particle_renderer_draw(GP(resource), GP(cmd), GP(renderer), GP(info));
}
PATCH_FUNC(0x8012b940, word(0xf9400008), body(0xe6c87c741cfe4834), aapcs, w0, vfx_handle_is_alive, as(x0, handle)) {
    return hr_host_spine_vfx_handle_is_alive(GP(handle));
}
PATCH_FUNC(0x8012ba70, word(0xf940042b), body(0xcc2667a499fc6eee), aapcs, none, vfx_eset_set_matrix, as(x0, eset), as(x1, matrix)) {
    hr_host_spine_vfx_eset_set_matrix(GP(eset), GP(matrix));
}
PATCH_FUNC(0x8012f6e0, word(0x3942c408), body(0xe2ba26cb3e0b9625), aapcs, none, vfx_eset_fade, as(x0, eset), as(w1, immediate)) {
    hr_host_spine_vfx_eset_fade(GP(eset), immediate);
}
PATCH_FUNC(0x8027bfe0, word(0xd503237f), body(0xd9caa5b1542e4f0d), aapcs, none, vfx_draw_by_method, as(x0, fog), as(x1, gfx),
           as(w2, index), as(w3, method), as(x4, view), as(x5, views), as(w6, width), as(w7, height)) {
    hr_host_spine_vfx_draw_by_method(GP(fog), GP(gfx), index, method, GP(view), GP(views), width, height);
}
PATCH_FUNC(0x8027b740, word(0xd503237f), body(0xcd0dcd69498e2751), aapcs, none, vfx_draw_view_kind_method, as(x0, view), as(x1, gfx),
           as(w2, method), as(w3, kind), as(x4, view_rows), as(x5, projection), as(x6, camera), as(w7, cull_plane_set_index)) {
    hr_host_spine_vfx_draw_view_kind_method(GP(view), GP(gfx), method, kind, GP(view_rows), GP(projection),
                                            camera ? GP(camera) : NULL, cull_plane_set_index);
}
PATCH_FUNC(0x8002a590, word(0xf9400000), body(0x89e31f14ebffdb63), aapcs, x0, vfx_handle_eset, as(x0, handle)) {
    return G64(handle);
}
PATCH_FUNC(0x8012f400, word(0xaa1f03e4), body(0xf0fe1d2dd079d2cc), aapcs, none, ptcl_eset_create_id, as(x0, system), as(w1, res_id),
           as(w2, set_id), as(w3, group), as(x8, out)) {
    hr_host_spine_vfx_system_eset_create_id(GP(system), res_id, set_id, group, 0, GP(out));
}
PATCH_FUNC(0x800ad840, word(0xd503237f), body(0x3989b6c942d52102), aapcs, none, vfx_write_group_gpu_data, as(x0, system), as(w1, group),
           as(w2, copy)) {
    hr_host_spine_vfx_write_group_gpu_data(GP(system), group, copy);
}
PATCH_FUNC(0x80664620, word(0xd503237f), body(0x188337f2c04deb4d), aapcs, none, vfx_compute_pass, as(x0, system), as(x1, command),
           as(w2, program), as(w3, copy), as(x4, method_mask), as(x5, view), as(w6, core)) {
    hr_host_spine_vfx_compute_pass(GP(system), GP(command), program, copy, method_mask, GP(view), core);
}
PATCH_FUNC(0x812abfa0, word(0xd503237f), body(0x02e43f502a0f48c6), aapcs, none, vfx_system_eset_recreate, as(x0, system), as(x1, set),
           as(w2, res_id), as(w3, set_id), as(x8, out)) {
    hr_host_spine_vfx_system_eset_recreate(GP(system), GP(set), res_id, set_id, GP(out));
}
PATCH_FUNC(0x809edb50, word(0xd503237f), body(0x7196ec962997c078), aapcs, none, pass_copy_target,
           as(x0, from), as(x1, holder), as(x2, to)) {
    static volatile int32_t n;
    count_call(&n, "pass_copy_target");
    hr_host_spine_copy_texture(GP(from), GP(holder), GP(to));
}
PATCH_FUNC(0x80279e10, word(0xd503237f), body(0xb0c0e39b27e118d2), aapcs, w0, scene_listener_draw,
           as(x0, scene), as(x1, event)) {
    static volatile int32_t n;
    count_call(&n, "scene_listener_draw");
    hr_host_spine_cube_face(GP(scene), GP(event));
    return 1;
}
PATCH_FUNC(0x802ab6c0, word(0xd503237f), body(0x261cf3f5acec056c), aapcs, x0, pass_draw_main_screen,
           as(x0, screen), as(x1, holder)) {
    static volatile int32_t n;
    count_call(&n, "pass_draw_main_screen");
    const uint64_t buffer = hr_host_spine_main_screen(GP(screen), GP(holder));
    return buffer;
}
PATCH_FUNC(0x80285b00, word(0xd503237f), body(0x0b080d6dddd1f3e9), aapcs, none, pass_final_blit,
           as(x0, blit), as(x1, holder), as(x2, window)) {
    static volatile int32_t n;
    count_call(&n, "pass_final_blit");
    hr_host_spine_window_blit(GP(blit), GP(holder), GP(window));
}
PATCH_FUNC(0x8006cd60, word(0xd503237f), body(0xa2d4d563fdbda77b), aapcs, none, layer_list_record_post,
           as(x0, display), as(x1, layer), as(w2, sort_key)) {
    static volatile int32_t n;
    count_call(&n, "layer_list_record_post");
    hr_host_spine_layer_list_record_post(GP(display), GP(layer), (int32_t)sort_key);
}
PATCH_FUNC(0x8006e160, word(0xd503237f), body(0xbccec00ed2761b58), aapcs, none, layer_item_step,
           as(x0, layer), as(x1, step)) {
    static volatile int32_t n;
    count_call(&n, "layer_item_step");
    hr_host_spine_layer_item_step(GP(layer), GP(step));
}
/* the 3D layer's draw, and the function object that calls it (the compiler copied the draw into it). The steps they lead to
   have no other callers (guest(): the functions the steps run) */
PATCH_FUNC(0x83613900, word(0x79510808), body(0xf1d3b1bd9353bd4d), aapcs, none, layer_3d_draw_method,
           as(x0, layer), as(x1, step)) {
    hr_host_spine_layer_3d_draw(GP(layer), GP(step));
}
PATCH_FUNC(0x8006f8b0, word(0xf9400408), body(0x93a1039b97e33923), aapcs, none, layer_3d_delegate_invoke,
           as(x0, delegate), as(x1, step)) {
    hr_host_spine_layer_item_invoke(GP(delegate), GP(step));
}

/* ---- the node's parts 9, 0xa and 0xf of job_scheduler, in its order, with nothing between them: their bits are taken out of the node's
   word (w23) before the game tests it, and libs runs them where the last one is tested. The game keeps its own state and goes on after it */
enum { NODE_PARTS = 1 << 9 | 1 << 10 | 1 << 15 };
static _Thread_local uint32_t t_parts;
static void note_node(uint32_t word) {   /* (which bits run on which threads: each thread's new bits once; debug.logpatch) */
    static _Thread_local uint32_t seen;
    if (word & ~seen) {
        seen |= word;
        if (spine_log_counts()) hos_log("frame spine: job_scheduler: bits %#x run on this thread so far", seen);
    }
}
PATCH_AT(0x80080868, word(0xb94012d7), after, w23, spine_node_begin, w23) {
    note_node(w23);
    t_parts = 0;
    t_parts = w23 & NODE_PARTS;
    /* (a word with no bits left would skip the node: bit 31, which nothing tests, stands in for the ones taken out) */
    return t_parts ? (w23 & ~(uint32_t)NODE_PARTS) | 1u << 31 : w23;
}
PATCH_AT(0x800809d4, word(0x5280003c), after, none, spine_node_parts, guest(computed)) {
    const uint32_t parts = t_parts;
    t_parts = 0;
    if (parts) hr_host_spine_record_frame(parts);
}
/* (the other scheduler: does it run?) */
static void note_other(const char *name) {
    static _Thread_local int n;
    if (n++ < 2) hos_log("frame spine: %s runs on this thread", name);
}
PATCH_AT(0x80083960, word(0xd503237f), before, none, spine_virtual_ran) { note_other("job_scheduler_virtual"); }
/* (a layer job's own run: the game calls it for the third list of layers, part 0xd of the node) */
PATCH_FUNC(0x80083580, word(0xf9400c01), body(0xdc4477d8dfeb6a1a), aapcs, none, spine_layer_job,
           as(x0, job)) {
    static volatile int32_t n;
    count_call(&n, "a layer job the game runs");
    hr_host_spine_layer_job_run(GP(job));
}

/* render_job_record 0x80084de0, from eng_jobs.c's patch of it */
void spine_render_job(uint64_t queue, uint64_t holder, uint64_t pool, uint64_t key, uint64_t pass, uint64_t range, uint64_t arg) {
    static volatile int32_t n;
    count_call(&n, "render_job_record");
    hr_host_spine_render_job(GP(queue), GP(holder), GP(pool), GP(key), GP(pass), GP(range), GP(arg));
}
PATCH_FUNC(0x80681320, word(0xd503237f), body(0x986772dbb59ae789), aapcs, none, pass_draw_inline,
           as(x0, queue), as(x1, holder), as(x2, key), as(x3, pass), as(x4, range), as(x5, flags), as(x6, out), as(x7, arg)) {
    static volatile int32_t n;
    count_call(&n, "pass_draw_inline");
    hr_host_spine_pass_inline(GP(queue), GP(holder), GP(key), GP(pass), GP(range), (uint32_t)flags, GP(out), GP(arg));
}

PATCH_FUNC(0x806688c0, word(0xd503237f), body(0x1e20a7a1df2bc31a), aapcs, w0, pass_jobs,
           as(x0, view), as(x1, holder), as(w2, pass)) {
    static volatile int32_t n;
    count_call(&n, "pass_job_caller");
    return hr_host_spine_pass_jobs(GP(view), GP(holder), (uint32_t)pass);
}
PATCH_FUNC(0x8028a2a0, word(0xd503237f), body(0xcc7972a5aa0183c0), aapcs, none, pass_key,
           as(x0, view), as(x1, holder), as(x2, key)) {
    static volatile int32_t n;
    count_call(&n, "pass_key_draw");
    hr_host_spine_pass_key(GP(view), GP(holder), GP(key));
}
PATCH_FUNC(0x8008fc00, word(0x3941880b), body(0x233eb0a0ed714e67), aapcs, w0, draw_material_bind,
           as(x0, context), as(x1, item), as(x30, lr)) {
    static volatile uint64_t callers[16];   /* (the return addresses seen, once each) */
    for (uint32_t i = 0; i < sizeof callers / sizeof *callers; i++) {
        if (callers[i] == lr) break;
        if (callers[i]) continue;
        callers[i] = lr;
        hos_log("frame spine: draw_material_bind: called by the game too, return to %#llx", (unsigned long long)lr);
        break;
    }
    return hr_host_spine_material_bind(GP(context), GP(item));
}

/* The environment block's write (the first draw of a frame that binds it; 14 functions of the game call it) */
PATCH_FUNC(0x808a3050, word(0xd503237f), body(0x428704bed4686102), aapcs, none, ubo_env_block_write,
           /* (two of the casts; the body has an indirect call, so the others are covered) */
           sp, as(x0, pass), as(w1, index)) {
    static volatile int32_t n;
    count_call(&n, "ubo_env_block_write");
    hr_host_spine_env_block_write(GP(pass), (int32_t)index);
}

/* The choice of the 3D's scale. */
PATCH_FUNC(0x80825aa0, word(0xd503237f), body(0x9d50b626cf21c98a), aapcs, x0, resolution_update, as(x0, resolution), as(x1, frame)) {
    return hr_host_spine_resolution_update(GP(resolution), GP(frame));
}

/* The sizes the 3D's scale is taken from, and the start of its choice. */
PATCH_FUNC(0x80ea2f30, word(0xd503237f), body(0xe701b545072fcbe9), aapcs, none, base_resolution, as(x0, scene), as(w1, mode)) {
    hr_host_spine_base_resolution(GP(scene), (int32_t)mode);
}
PATCH_FUNC(0x831f41d0, word(0xd503237f), body(0xd54971cad313a89f), aapcs, none, resolution_restart, as(x0, scene)) {
    hr_host_spine_resolution_restart(GP(scene));
}

extern volatile uint64_t hos_res_module;   /* (runtime/nn_vi.c logs the 3D's scale from it) */
/* The scene's update before its pictures */
PATCH_FUNC(0x831f3200, word(0x39788008), body(0x8276292566fdd672), aapcs, none, scene_update, as(x0, scene), as(w1, paused)) {
    hos_res_module = scene;
    hr_host_spine_scene_update(GP(scene), paused);
}

PATCH_FUNC(0x806702e0, word(0xd503237f), body(0xa9089638bcebe7ee), aapcs, none, display_update, as(x0, settings), as(x1, target)) {
    hr_host_spine_display_update(GP(settings), GP(target));
}

/* The sun shadow's quality object (its sizes: our setting). */
PATCH_FUNC(0x80ea2450, word(0xd503237f), body(0x31f0ddf245d011d4), aapcs, none, sun_shadow_quality_init, as(x0, quality), as(x1, context),
           as(x2, heap)) {
    hr_host_spine_sun_shadow_quality_init(GP(quality), GP(context), GP(heap));
    const uint16_t *s = (const uint16_t *)GP(quality + 0x78);
    hos_log("frame spine: sun shadow sizes by libs: %u %u %u %u %u %u %u %u %u", s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7], s[8]);
}

/* ---- the view's depths (libs agl_DepthBufferDraw, gsys_DepthPasses) */
PATCH_FUNC(0x8067a5f0, word(0xd503237f), body(0x054c5dce71c147cc), aapcs, none, pass_nld_levels,
           as(x0, config), as(x1, holder), as(w2, view_slot)) {
    static volatile int32_t n;
    count_call(&n, "pass_nld_levels");
    hr_host_spine_linear_depths(GP(config), GP(holder), (uint32_t)view_slot);
}
PATCH_FUNC(0x8067a850, word(0xd503237f), body(0x91bfd9281322366e), aapcs, none, pass_nld_level,
           as(x0, config), as(x1, holder), as(w2, view_slot), as(w3, mask), as(w4, second), as(w5, quarter), as(w6, from_linear)) {
    static volatile int32_t n;
    count_call(&n, "pass_nld_level");
    hr_host_spine_reduced_depth(GP(config), GP(holder), (uint32_t)view_slot, (uint32_t)mask, (uint32_t)second, (uint32_t)quarter, (uint32_t)from_linear);
}
PATCH_FUNC(0x80679b70, word(0xd503237f), body(0x97095ff04c8d515c), aapcs, none, pass_nld_chain,
           as(x0, buffer), as(x1, holder), as(w2, level)) {
    static volatile int32_t n;
    count_call(&n, "pass_nld_chain");
    hr_host_spine_depth_allocate_linear(GP(buffer), GP(holder), (uint32_t)level);
}
PATCH_FUNC(0x80038030, word(0xd503237f), body(0x6b86c6bdbb695355), aapcs, none, depth_level_draw,
           as(x0, buffer), as(x1, holder), as(w2, level), as(w3, flags)) {
    static volatile int32_t n;
    count_call(&n, "depth_level_draw");
    hr_host_spine_depth_draw(GP(buffer), GP(holder), (uint32_t)level, (uint32_t)flags);
}
/* ---- the see-through models' depth, the light clusters */
PATCH_FUNC(0x80680b80, word(0xd503237f), body(0x4abf964b8683bf9a), aapcs, none, pass_xlu_zprepass,
           as(x0, groups), as(x1, holder), as(x2, view), as(w3, item_mask), as(w4, quiet), as(x5, arg), as(w6, camera)) {
    static volatile int32_t n;
    count_call(&n, "pass_xlu_zprepass");
    hr_host_spine_xlu_zprepass(GP(groups), GP(holder), GP(view), (uint32_t)item_mask, (uint32_t)quiet, GP(arg), (uint32_t)camera);
}
/* ---- the view's targets cleared */
/* ---- the view's depth prepared, and its copy for the soft edges */
/* ---- the foliage's dispatches, the occlusion depth and the camera alpha (called by pass_vegetation_compute) */
PATCH_FUNC(0x80684b20, word(0xd503237f), body(0xe971bc6e88170660), aapcs, w0, occlusion_queries, as(x0, set), as(x1, holder), as(w2, view), as(w3, report)) {
    static volatile int32_t n;
    count_call(&n, "occlusion_queries");
    const uint64_t drawn = hr_host_spine_occlusion_queries(GP(set), GP(holder), (uint32_t)view, (uint32_t)report);
    return drawn;
}
/* ---- the last frame's textures moved, and the shading rates' image */
