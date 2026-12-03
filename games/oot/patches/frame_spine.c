/* Game patch: the translated frame (docs/graphics/seam/frame-spine.md). With hr.spine each function below runs libs' code
   (hrhost) instead of the game's, on the game's objects and threads; the NVN calls it makes go to the renderer's functions,
   as the game's do, and what is not translated yet runs in the game (engine_CallList.h). Off: the game's own function */
#include <stdio.h>
#include <string.h>
#include "hos.h"
#include "image_symbols.h"
#include "os.h"
#include "patches.h"
#include "renderer.h"
#include "settings.h"
#include "spine_addresses.h"
#include "spine_check.h"
#include "../../../hrhost/hr_host.h"
#include "../../../libs/include/engine/engine_CallList.h"
#include "../../../libs/include/nvn/nvn_ProcList.h"

uint64_t nvn_native_proc(const char *name);   /* nvn_native.c */
const hr_host_api *hr_host_table(void);       /* hr_host.c */
void eng_jobs_set_view(uint64_t view);        /* eng_jobs.c */
uint64_t hos_tls_value(uint32_t slot);        /* hos_thread.c */
void imp__ZN2nn2os9LockMutexEPNS0_9MutexTypeE(Ctx *c);     /* nn_os_sync.c */
void imp__ZN2nn2os12TryLockMutexEPNS0_9MutexTypeE(Ctx *c);
void imp__ZN2nn2os15InitializeMutexEPNS0_9MutexTypeEbi(Ctx *c);
void imp__ZN2nn2os11UnlockMutexEPNS0_9MutexTypeE(Ctx *c);
void imp__ZN2nn2os11YieldThreadEv(Ctx *c);                 /* hos_thread.c */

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
    static result nvn_##name parameters {                                                                    \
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
    static void nvn_##name parameters {                                                                      \
        static uint64_t proc;                                                                                \
        const float values[] = {__VA_ARGS__};                                                                \
        call_nvn_floats(&proc, "nvn" #name, cmd, values, sizeof values / sizeof *values);                    \
    }
NVN_FLOAT_PROC_LIST(NVN_FLOAT_STUB)
#define FLOATS(...) {__VA_ARGS__}
#define NVN_MIXED_STUB(name, parameters, cmd, floats, ...)                                                   \
    static void nvn_##name parameters {                                                                      \
        static uint64_t proc;                                                                                \
        const uint64_t args[] = {ARG(cmd), ARGS(__VA_ARGS__)};                                         \
        const float values[] = FLOATS floats;                                                                \
        call_nvn_mixed(&proc, "nvn" #name, args, sizeof args / sizeof *args, values, sizeof values / sizeof *values); \
    }
NVN_MIXED_PROC_LIST(NVN_MIXED_STUB)
#define NVN_FIELD(result, name, parameters, ...) result(*name) parameters;
#define NVN_FLOAT_FIELD(name, parameters, ...) void(*name) parameters;
struct spine_nvn { NVN_PROC_LIST(NVN_FIELD) NVN_FLOAT_PROC_LIST(NVN_FLOAT_FIELD) NVN_MIXED_PROC_LIST(NVN_FLOAT_FIELD) };
#define NVN_FLOAT_ENTRY(name, parameters, ...) .name = nvn_##name,
#define NVN_ENTRY(result, name, parameters, ...) .name = nvn_##name,
static const spine_nvn s_nvn = {NVN_PROC_LIST(NVN_ENTRY) NVN_FLOAT_PROC_LIST(NVN_FLOAT_ENTRY) NVN_MIXED_PROC_LIST(NVN_FLOAT_ENTRY)};

/* ---- the game's functions that are not translated yet */
GUEST_FN(0x8093aea0, none, layer_capture_begin, as(x0, void *, capture), as(x1, void *, holder), as(x2, const void *, texture));
GUEST_FN(0x81002bd0, none, pass_static_shadow_end, as(x0, void *, shadow), as(x1, void *, holder));
GUEST_FN(0x8006fc90, none, cull_geometry_draw_view, as(x0, void *, geometry), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x8086e790, none, pass_cubemap_filter_caller, as(x0, void *, entry), as(x1, void *, holder));
GUEST_FN(0x8022d9c0, w0, gamedata_get_bool, as(x0, const void *, table), as(x1, uint8_t *, out), as(w2, uint32_t, hash));
GUEST_FN(0x803e2a60, x0, f_803e2a60);
GUEST_FN(0x802d4280, x0, f_802d4280, as(x0, const uint64_t *, name));
static uint32_t game_data_bool(const void *table, uint8_t *out, uint32_t hash) { return gamedata_get_bool(table, out, hash); }
/* (the resource with the fallback of a foliage value) */
static const void *wm_global_param(void) {
    const uint64_t name = f_803e2a60();
    const uint64_t found = f_802d4280(&name);
    return found ? GP(found) : NULL;
}
GUEST_FN(0x82e39e40, none, grass_cut_owner_event, as(x0, void *, owner));
/* (an event of game logic: while libs' version is compared, the game's has sent it already) */
static void grass_cut_owner_tell(void *owner) {
    if (!spine_check_state_is_second()) grass_cut_owner_event(owner);
}
GUEST_FN(0x808a9970, none, env_cube_entry_release, as(x0, void *, entry), as(w1, uint32_t, keeps));
GUEST_FN(0x835bc620, none, probe_objects_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, view), as(w3, uint32_t, probe));
GUEST_FN(0x835397a0, none, layer_list_submit, as(x0, void *, list), as(w1, uint32_t, kind), as(w2, uint32_t, isLast), as(w3, uint32_t, unk));
GUEST_FN(0x834bb8a0, none, draw_holder_wait, as(x0, void *, holder));
GUEST_FN(0x8027f2b0, none, post_pass_at, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view), as(w3, int32_t, point));
GUEST_FN(0x8125af80, none, vfx_emitter_construct, as(x0, void *, emitter), as(x1, const void *, owner));
GUEST_FN(0x812b9c10, none, vfx_draw_list_add, as(x0, void *, list), as(x1, const void *, entry));
GUEST_FN(0x8360de60, none, pass_extra_depth, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view), as(w3, uint32_t, unk));
GUEST_FN(0x8351dd30, none, shadow_reduced_release, as(x0, void *, reduced));
GUEST_FN(0x8351dda0, none, shadow_reduced_allocate, as(x0, void *, reduced), as(x1, void *, holder), as(x2, void *, texture), as(w3, uint32_t, unk));
GUEST_FN(0x835666b0, none, shadow_cascade_debug_draw, as(x0, void *, record), as(x1, void *, holder), as(x2, void *, fit), as(x3, const void *, camera), as(x4, const void *, projection));
GUEST_FN(0x835698a0, none, shadow_target_debug_draw, as(x0, void *, target), as(x1, void *, holder), as(w2, uint32_t, cascade), as(x3, const void *, matrix), as(x4, const void *, camera), as(x5, const void *, projection));
GUEST_FN(0x835a5a20, none, object3100_view_end, as(x0, void *, object), as(w1, uint32_t, viewSlot));
GUEST_FN(0x8360c0a0, none, reflection_view_end, as(x0, void *, reflection), as(w1, uint32_t, viewSlot));
GUEST_FN(0x834c2000, none, view_item_object90_end, as(x0, void *, object), as(w1, int32_t, view));
GUEST_FN(0x80273120, none, view_targets_free_at_effects, as(x0, void *, deferred), as(x1, void *, view));
GUEST_FN(0x83579320, none, view_helper_object78_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, void *, buffer), as(x4, void *, unk));
GUEST_FN(0x8356dd10, x0, lens_flare_parameters, as(x0, const void *, flare));
GUEST_FN(0x836143e0, none, debug_values_make, as(x0, void *, values), as(x1, void *, view), as(x2, void *, config));
GUEST_FN(0x835725b0, none, debug_object_draw_a, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, void *, values));
GUEST_FN(0x809ef7f0, none, output_object_begin, as(x0, void *, object), as(x1, void *, holder));
GUEST_FN(0x8354c700, none, output_object_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, void *, buffer));
GUEST_FN(0x80273630, none, post60_view_end, as(x0, void *, object), as(w1, uint32_t, viewSlot), as(w2, uint32_t, unk));
GUEST_FN(0x834c2630, none, volume_mask_camera_set, as(s0, float, nearDistance), as(s1, float, farDistance), as(x0, void *, mask), as(w1, uint32_t, viewSlot), as(x2, const void *, projection), as(x3, const void *, viewMatrix));
GUEST_FN(0x834c1e80, none, volume_mask_models_draw, as(x0, void *, mask), as(x1, void *, holder), as(w2, uint32_t, viewSlot));
GUEST_FN(0x834c47d0, none, volume_mask_draw, as(x0, void *, mask), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, void *, depth));
GUEST_FN(0x806699a0, none, star_context_make, as(x0, void *, context), as(x1, const void *, view), as(x2, const void *, projection));
GUEST_FN(0x834c0e00, none, star_field_draw, as(x0, void *, unused), as(x1, void *, holder), as(x2, const void *, context), as(x3, const void *, data));
GUEST_FN(0x806559e0, none, vfx_star_ctx, as(x0, void *, stars), as(x1, void *, holder), as(x2, const void *, context), as(x3, const void *, data));
GUEST_FN(0x802b9490, none, sky_model_draw, as(x0, void *, object), as(x1, void *, holder), as(x2, const void *, matrix), as(x3, void *, model), as(w4, uint32_t, kind));
GUEST_FN(0x831fa8f0, none, volume_fog_draw, as(x0, void *, object), as(x1, void *, holder), as(x2, void *, view), as(w3, uint32_t, flag));
GUEST_FN(0x806638b0, none, shading_rate_finish, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot));
GUEST_FN(0x8065f690, none, shading_rate_set, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(w3, uint32_t, flag));
GUEST_FN(0x8048d2f0, none, map_frame_hook, as(x0, void *, object), as(x1, void *, holder));
GUEST_FN(0x8354c2e0, none, bloom_debug_draw, as(x0, const void *, bloom), as(x1, void *, holder), as(w2, uint32_t, view), as(w3, uint32_t, kind), as(x4, const void *, buffer));
GUEST_FN(0x83613830, w0, vfx_view_has_method, as(x0, const void *, view), as(w1, uint32_t, method));
GUEST_FN(0x83af0640, x0, actor_model_list, as(x0, void *, actor));
GUEST_FN(0x807e5bb0, none, model_list_point_calc, as(x0, void *, list), as(x1, void *, sphere));
GUEST_FN(0x80939bd0, none, texture_copy_levels, as(x0, void *, from), as(x1, void *, holder), as(x2, void *, to));
GUEST_FN(0x836cd3e0, none, snapshot_request_repeat, as(x0, void *, request));
GUEST_FN(0x836ccd80, none, snapshot_request_move, as(x0, void *, list), as(x1, void *, node));
GUEST_FN(0x802b8d70, none, fluid_view_draw, as(x0, void *, object), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x831f4490, none, scene_cull_gate, as(x0, void *, object), as(x1, void *, holder), as(x2, void *, compute), as(x3, void *, view));
GUEST_FN(0x8025b910, x0, sead_persp_proj_inline_a, as(x0, void *, projection));
static const void *projection_matrix(void *projection) { return (const void *)(uintptr_t)sead_persp_proj_inline_a(projection); }
GUEST_FN(0x80290cc0, none, prepare_requests, as(x0, void *, requests), as(x1, void *, holder));
GUEST_FN(0x80291950, none, pass_end_view_images, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, void *, pipeline), as(x4, void *, inputs), as(x5, void *, unk));
GUEST_FN(0x80291850, none, sky_bake_on_demand_gate, as(x0, void *, sky), as(x1, void *, holder), as(w2, uint32_t, viewSlot));
GUEST_FN(0x80291c60, none, noise_gen_holder_render, as(x0, void *, object), as(x1, void *, holder));
GUEST_FN(0x806986e0, none, color_copy_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, kind), as(x3, const void *, target), as(x4, const void *, viewport));
GUEST_FN(0x80696dd0, none, color_copy_end_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, const void *, size));
GUEST_FN(0x80697fd0, none, color_copy_middle_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, void *, view));
GUEST_FN(0x80697170, none, color_copy_texture_part_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, void *, view));
GUEST_FN(0x831f7f00, none, color_copy_optional_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, void *, view));
GUEST_FN(0x80697e10, none, color_copy_first_draw, as(x0, void *, object), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x80698290, none, color_copy_layers_draw, as(x0, void *, object), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x80697ce0, none, color_copy_last_draw, as(x0, void *, object), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x80587b30, x0, cull_gather_queue_pop, as(x0, void *, queue));
GUEST_FN(0x82c235c0, none, cull_gather_done_push, as(x0, void *, queue), as(x1, void *, query));
GUEST_FN(0x801b1a30, x0, bake_light_lists, as(x0, void *, manager));
GUEST_FN(0x831fb660, none, color_copy_textures_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, const void *, config));
GUEST_FN(0x831e4fe0, none, color_copy_result_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, const void *, input));
GUEST_FN(0x80696910, none, color_copy_second_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, kind), as(x3, const void *, argument), as(x4, const void *, target), as(x5, const void *, viewport));
GUEST_FN(0x8027f6e0, w0, reduced_target_begin, as(x0, void *, config), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(w3, uint32_t, isQuat));
GUEST_FN(0x836c4ab0, none, reduced_target_end, as(x0, void *, config), as(x1, void *, holder), as(w2, uint32_t, viewSlot));
GUEST_FN(0x8351d360, none, reduced_depth_draw, as(x0, void *, depthBuffer), as(x1, void *, holder), as(w2, uint32_t, flagsA), as(w3, uint32_t, flagsB));
GUEST_FN(0x83539e90, none, blit_overlay, as(x0, void *, overlay), as(x1, void *, holder), as(x2, void *, window));
GUEST_FN(0x83621ef0, none, smaa_draw, as(x0, void *, smaa), as(x1, void *, holder), as(w2, uint32_t, viewSlot), as(x3, void *, buffer), as(x4, void *, viewport), as(x5, void *, color));
GUEST_FN(0x81502210, none, ndsr_network_run_kind1, as(x0, void *, network), as(x1, void *, commands), as(x2, void *, arguments));
GUEST_FN(0x815022c0, none, ndsr_network_run_kind2, as(x0, void *, network), as(x1, void *, commands), as(x2, void *, arguments));
GUEST_FN(0x82e3e830, none, light_actor_restart, as(x0, void *, actor));
GUEST_FN(0x80383bc0, w0, resource_handle_update, as(x0, void *, handle), as(x1, uint64_t, unk));
GUEST_FN(0x80717dd0, w0, resource_handle_is_failed, as(x0, const void *, handle));
GUEST_FN(0x801b4090, none, resource_handle_release, as(x0, void *, handle));
GUEST_FN(0x80ea3470, none, ndsr_stage_settings, as(x0, void *, scene));
GUEST_FN(0x815020a0, none, smaa_graphics, as(x0, void *, network), as(x1, void *, commands), as(x2, void *, arguments));
GUEST_FN(0x83563500, none, layer_display_restart, as(x0, void *, display));
GUEST_FN(0x835632e0, none, layer_display_draw, as(x0, void *, display), as(x1, void *, holder));
GUEST_FN(0x802abb40, none, layer_display_lists_end, as(x0, void *, display));
GUEST_FN_PTR(p_demo_is_ending, w0, as(x0, void *, sequence));
GUEST_FN_PTR(p_smaa_output_is_ready, w0, as(x0, void *, object));
GUEST_FN_PTR(p_cube_filter_curve_is_on, w0, as(x0, const void *, curve));
GUEST_FN_PTR(p_cube_filter_curve, none, as(s0, float, value), as(x0, const void *, curve), as(x1, void *, result));
GUEST_FN_PTR(p_smaa_output_draw, none, as(x0, void *, object), as(x1, void *, holder), as(x2, void *, input));
GUEST_FN(0x8027aa60, none, layer3d_frame_output, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view), as(x3, void *, helper), as(w4, uint32_t, result));
GUEST_FN(0x80270700, none, depth_buffer_last_end, as(x0, void *, depthBuffer), as(x1, void *, holder));
GUEST_FN(0x8006ff50, none, view_turn_copy, as(x0, void *, turns), as(x1, void *, holder), as(w2, uint32_t, view),
         as(x3, void *, buffer), as(x4, void *, viewport));
GUEST_FN(0x800700a0, none, debug_view_write, as(x0, void *, object), as(x1, void *, view), as(x2, void *, config));
GUEST_FN(0x806dc370, none, debug_view_flip, as(x0, void *, object), as(x1, void *, view));
GUEST_FN(0x834bb6b0, none, draw_holder_finish, as(x0, void *, holder));
GUEST_FN(0x80c4f3f0, none, local_shadow_memory_remake, as(x0, void *, manager), as(x1, void *, map), as(x2, void *, memory), as(w3, uint32_t, size));
GUEST_FN(0x831e6360, none, local_shadow_handle_write, as(x0, void *, map));
GUEST_FN(0x83562810, none, layer_debug_draw, as(x0, void *, layer), as(x1, void *, step));
GUEST_FN(0x835a2090, none, layer_dither_draw, as(x0, void *, object), as(x1, void *, holder), as(w2, uint32_t, unk),
         as(x3, void *, buffer), as(x4, void *, viewport));
GUEST_FN(0x835a00b0, none, layer_capture_draw, as(x0, void *, object), as(x1, void *, holder), as(x2, void *, buffer),
         as(x3, void *, viewport));
GUEST_FN(0x8093dc50, none, gpu_memory_release, as(x0, void *, address));
GUEST_FN(0x80c49380, none, dta_pool_record_create, as(x0, void *, record), as(w1, uint32_t, unk), as(w2, uint32_t, index), as(w3, uint32_t, arenas),
         as(w4, uint32_t, textures), as(x5, uint64_t, size), as(w6, uint32_t, flags), as(x7, void *, heap));
GUEST_FN(0x83558ab0, none, dta_check_leaks, as(x0, void *, allocator));
GUEST_FN(0x836d3430, none, vfx_item_draw_3, as(x0, const void *, model), as(x1, void *, holder), as(x2, void *, views), as(x3, const void *, pass), as(w4, uint32_t, view), as(x5, void *, context));
GUEST_FN(0x80279c60, none, vfx_item_draw_6, as(x0, const void *, model), as(x1, void *, holder), as(x2, void *, views), as(x3, const void *, pass), as(w4, uint32_t, view), as(x5, void *, context));
GUEST_FN(0x8353a610, none, program_shaders_select, as(x0, void *, program));
GUEST_FN(0x80084de0, none, render_job_record, as(x0, void *, queue), as(x1, void *, holder), as(x2, uint64_t, pool), as(x3, const void *, key),
         as(x4, const void *, pass), as(x5, const void *, range), as(x6, void *, arg));
GUEST_FN(0x836273f0, none, render_job_report, as(x0, void *, object), as(x1, void *, arg));
GUEST_FN(0x8006e970, none, profiler_begin, as(x0, void *, profiler), as(x1, void *, name), as(w2, uint32_t, color));
GUEST_FN(0x80668fc0, none, pass_sun_shadow, as(x0, void *, shadow), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x836144b0, x0, debug_clear_color_bytes, as(x0, void *, debug));
static const uint8_t *debug_clear_color(void *debug) { return (const uint8_t *)GP(debug_clear_color_bytes(debug)); }
GUEST_FN(0x834bd0e0, none, grid_occluder_draw, as(x0, void *, occluder), as(x1, void *, holder), as(x2, void *, buffer), as(x3, void *, viewport));
GUEST_FN(0x835b3870, w0, pass_gbuffer_begin, as(x0, void *, format), as(x1, void *, holder), as(x2, void *, viewport));
GUEST_FN(0x8067d890, none, pass_occlusion_grid_gather, as(x0, void *, buffer), as(x1, void *, holder));
GUEST_FN(0x83620810, none, probe_capture_step4, as(x0, void *, probeCapture), as(x1, void *, holder), as(x2, void *, view), as(x3, void *, config), as(w4, uint32_t, noVolumeMask));
GUEST_FN(0x802731c0, none, view_targets_free, as(x0, void *, config), as(w1, uint32_t, viewSlot), as(w2, uint32_t, targets));
GUEST_FN(0x80656e30, none, pass_shadow_after_ao, as(x0, void *, shadow), as(x1, void *, holder), as(x2, void *, view), as(x3, void *, config));
GUEST_FN(0x836189c0, none, pass_view_items, as(x0, void *, itemRenderer), as(x1, void *, holder), as(x2, void *, view), as(x3, void *, config), as(x4, void *, shadow));
GUEST_FN(0x83618cb0, none, pass_view_items_light, as(x0, void *, itemRenderer), as(x1, void *, holder), as(w2, int32_t, view), as(x3, void *, config), as(x4, void *, receiver), as(x5, void *, light));
GUEST_FN(0x8360daf0, w0, pass_deferred_shading_begin, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x8360dbe0, none, pass_deferred_shading_end, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x8028c510, w0, pass_depth_copy_gate, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x8360dcd0, none, pass_silhouette, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x8360d9b0, none, pass_depth_grid_late, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x80272ae0, none, depth_buffer_frame_end, as(x0, void *, depthBuffer), as(x1, void *, holder));
GUEST_FN(0x80664210, none, gsys_vfx_compute, as(x0, void *, vfx), as(x1, void *, holder), as(x2, void *, view), as(x3, void *, config), as(w4, uint32_t, point));
GUEST_FN(0x8067c9a0, none, linear_depth_steps, as(x0, void *, deferred), as(x1, void *, holder), as(w2, int32_t, point), as(x3, void *, view));
GUEST_FN(0x8360d180, none, gbuffer_textures_set, as(x0, void *, deferred), as(x1, void *, view));
GUEST_FN(0x835b4890, none, gbuffer_bind, as(x0, void *, format), as(x1, void *, holder), as(w2, int32_t, set));
GUEST_FN(0x8360d380, none, pass_gbuffer_blend, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x8360d430, none, pass_gbuffer_vfx, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x8360d6e0, w0, pass_pre_deferred_begin, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view), as(x3, void *, probeCapture));
GUEST_FN(0x8360d7b0, none, pass_pre_deferred_bind, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view), as(x3, void *, probeCapture));
GUEST_FN(0x836c3670, none, shading_set_bind, as(x0, void *, shading), as(x1, void *, holder), as(w2, int32_t, view));
GUEST_FN(0x8360a1b0, none, pass_pre_deferred_xlu, as(x0, void *, pipeline), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x8360da30, none, pass_pre_deferred_depth, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view));
GUEST_FN(0x836c36f0, none, shading_set_bind_cleared, as(x0, void *, shading), as(x1, void *, holder), as(w2, int32_t, view));
GUEST_FN(0x8360d820, none, pass_before_xlu, as(x0, void *, deferred), as(x1, void *, holder), as(x2, void *, view));


/* ---- the game's virtual functions (code: the pointer from the object's table, a host function) */
GUEST_FN_PTR(p_layer_job_run, none, as(x0, void *, job));
GUEST_FN_PTR(p_ui_pane_constants, none, as(x0, void *, content), as(x1, const void *, info));
GUEST_FN_PTR(p_font_sheet, x0, as(x0, const void *, font), as(w1, int32_t, index));
GUEST_FN_PTR(p_font_sheet_count, w0, as(x0, const void *, font));
GUEST_FN_PTR(p_font_sheet_block, x0, as(x0, const void *, sheet), as(x1, const void *, resource));
GUEST_FN_PTR(p_ui_memory_allocate, x0, as(x0, void *, allocator), as(x1, void *, pool), as(w2, int32_t, kind), as(x3, uint64_t, size), as(x4, uint64_t, alignment), as(x5, uint64_t, argument0), as(x6, uint64_t, argument1));
GUEST_FN_PTR(p_ui_memory_free, none, as(x0, void *, allocator), as(x1, void *, pool), as(x2, int64_t, offset), as(w3, int32_t, kind), as(x4, uint64_t, argument0), as(x5, uint64_t, argument1));
GUEST_FN_PTR(p_ui_texture_register, none, as(x0, void *, registrar), as(x1, void *, slot), as(x2, const void *, view));
GUEST_FN_PTR(p_font_sheet_unit, w0, as(x0, const void *, sheet));
GUEST_FN_PTR(p_vfx_object_call_command, w0, as(x0, void *, object), as(x1, void *, command), as(x2, void *, argument), as(x3, void *, info));
GUEST_FN_PTR(p_vfx_object_find_float, none, as(x0, void *, object), as(x1, const float **, out), as(x2, const char *, name), as(x3, uint64_t, length));
GUEST_FN_PTR(p_vfx_object_find, x0, as(x0, void *, object), as(x1, void *, info));
GUEST_FN(0x800a8df0, x0, gfx_buffer_map, as(x0, uint64_t, buffer));
GUEST_FN_PTR(p_vfx_object_query, x0, as(x0, const void *, object), as(x1, uint64_t, a), as(x2, uint64_t, b), as(x3, uint64_t, c));
GUEST_FN_PTR(p_vfx_renderer_count, w0, as(x0, void *, renderer), as(w1, int32_t, count), as(x2, void *, info));
GUEST_FN_PTR(p_vfx_primitive_bind, none, as(x0, void *, primitive), as(x1, void *, command), as(w2, int32_t, index), as(x3, void *, info));
GUEST_FN_PTR(p_vfx_primitive_draw, none, as(x0, void *, primitive), as(x1, void *, command), as(w2, int32_t, instances), as(w3, int32_t, base), as(x4, void *, info));
GUEST_FN_PTR(p_vfx_pass_draw, none, as(x0, void *, command), as(x1, void *, arguments));
GUEST_FN_PTR(p_vfx_particle_sort, none, as(x0, void *, entries), as(x1, int32_t *, count), as(x2, void *, arguments));
GUEST_FN_PTR(p_vfx_draw_key, s0, as(x0, void *, set), as(x1, const void *, arguments));
GUEST_FN_PTR(p_vfx_bind, none, as(x0, void *, system), as(x1, void *, camera));
GUEST_FN_PTR(p_layer_step_count, w0, as(x0, void *, layer));
GUEST_FN_PTR(p_layer_step_name, x0, as(x0, void *, layer), as(w1, int32_t, step));
GUEST_FN_PTR(p_layer_step_test, w0, as(x0, void *, layer), as(w1, int32_t, step));
GUEST_FN_PTR(p_layer_keeps_target, w0, as(x0, void *, layer));
GUEST_FN_PTR(p_layer_step_event, none, as(x0, void *, layer), as(x1, void *, step));
GUEST_FN_PTR(p_layer_item_event, none, as(x0, void *, layer), as(x1, void *, step), as(x2, void *, item));
GUEST_FN_PTR(p_layer_item_draw, none, as(x0, void *, object), as(x1, void *, step));
GUEST_FN_PTR(p_block_bind_stage, none, as(x0, const void *, block), as(x1, void *, cmd), as(w2, uint32_t, stage), as(w3, int32_t, slot),
             as(x4, uint64_t, address), as(x5, uint64_t, size));
GUEST_FN_PTR(p_render_target_update, none, as(x0, void *, target));
GUEST_FN_PTR(p_render_buffer_begin, none, as(x0, void *, buffer), as(x1, void *, holder));
GUEST_FN_PTR(p_lens_flare_draw, none, as(x0, void *, flare), as(x1, void *, holder), as(w2, uint32_t, view), as(x3, void *, buffer), as(x4, const void *, viewport),
             as(x5, const void *, flare_view), as(x6, void *, occlusion));
GUEST_FN_PTR(p_render_buffer_end, none, as(x0, void *, buffer), as(x1, void *, holder));
GUEST_FN_PTR(p_runtime_cast, x0, as(x0, void *, object), as(x1, const void *, type));
GUEST_FN_PTR(p_profiler_end, none, as(x0, void *, profiler), as(w1, uint32_t, core));
GUEST_FN_PTR(p_work_item_camera, none, as(x0, void *, item), as(x1, void *, view));
GUEST_FN_PTR(p_listener_view_event, none, as(x0, void *, listener), as(w1, uint32_t, event), as(x2, void *, pipeline), as(x3, void *, view));
GUEST_FN_PTR(p_listener_step, none, as(x0, void *, listener), as(x1, void *, holder), as(w2, uint32_t, phase), as(x3, void *, pipeline),
             as(x4, void *, view));
GUEST_FN_PTR(p_listener_draw, none, as(x0, void *, listener), as(x1, void *, holder), as(w2, uint32_t, point), as(x3, void *, pipeline),
             as(x4, void *, view));
GUEST_FN_PTR(p_listener_draw_end, none, as(x0, void *, listener), as(x1, void *, holder), as(w2, uint32_t, point), as(x3, void *, pipeline),
             as(x4, void *, view));
GUEST_FN_PTR(p_listener_camera_written, none, as(x0, void *, listener), as(x1, void *, view), as(x2, void *, pipeline));
GUEST_FN_PTR(p_heap_allocate, x0, as(x0, void *, heap), as(x1, uint64_t, size), as(w2, int32_t, alignment));
GUEST_FN_PTR(p_shape_item_draw, none, as(x0, const void *, item), as(x1, void *, context), as(w2, uint32_t, lod), as(w3, uint32_t, flags));
GUEST_FN_PTR(p_depth_target_changed, none, as(x0, void *, target));
GUEST_FN_PTR(p_shadow_entry_kind, w0, as(x0, const void *, object));
GUEST_FN_PTR(p_shape_item_prepare, none, as(x0, const void *, item));
GUEST_FN_PTR(p_model_item_draw, none, as(x0, void *, model), as(w1, uint32_t, kind), as(x2, void *, context));
GUEST_FN_PTR(p_vfx_item_before, none, as(x0, void *, holder), as(x1, void *, views), as(x2, const void *, pass), as(w3, uint32_t, view), as(x4, void *, context));
GUEST_FN_PTR(p_env_object_cast, x0, as(x0, const void *, object), as(x1, const void *, type));
GUEST_FN_PTR(p_unit_shape_count, w0, as(x0, const void *, unit));
GUEST_FN_PTR(p_projection_value, s0, as(x0, const void *, projection));
GUEST_FN_PTR(p_delegate_invoke, none, as(x0, const void *, delegate), as(x1, const void *, argument));
GUEST_FN_PTR(p_delegate_is_bound, w0, as(x0, const void *, delegate));
GUEST_FN_PTR(p_flag_object_count, w0, as(x0, const void *, object));
GUEST_FN_PTR(p_foliage_object_update, none, as(x0, void *, object), as(w1, uint32_t, view));
GUEST_FN_PTR(p_wind_source_wind, x0, as(x0, const void *, source), as(w1, int32_t, index));
GUEST_FN_PTR(p_depth_listener_is_set, w0, as(x0, void *, listener));
GUEST_FN_PTR(p_depth_listener_tell, none, as(x0, void *, listener), as(x1, void *, event));
GUEST_FN_PTR(p_cube_listener_call, none, as(x0, void *, listener), as(x1, void *, holder), as(x2, void *, event));
GUEST_FN_PTR(p_cube_target_set, none, as(x0, void *, target), as(x1, const void *, texture));
GUEST_FN_PTR(p_camera_matrix_update, none, as(x0, void *, camera), as(x1, void *, matrix));
GUEST_FN_PTR(p_settings_cast, x0, as(x0, void *, target), as(x1, const void *, type));
GUEST_FN_PTR(p_block_alignment, w0, as(x0, const void *, block));
#define CODE(p) ((uint64_t)(uintptr_t)(p))
static void layer_job_run(void *code, void *job) { p_layer_job_run(CODE(code), job); }
static void ui_pane_constants(void *code, void *content, const void *info) { p_ui_pane_constants(CODE(code), content, info); }
static void *font_sheet(void *code, const void *font, int32_t index) { return GP(p_font_sheet(CODE(code), font, index)); }
static int32_t font_sheet_count(void *code, const void *font) { return (int32_t)p_font_sheet_count(CODE(code), font); }
static void *font_sheet_block(void *code, const void *sheet, const void *resource) { return GP(p_font_sheet_block(CODE(code), sheet, resource)); }
static int64_t ui_memory_allocate(void *code, void *allocator, void *pool, int32_t kind, uint64_t size, uint64_t alignment, uint64_t argument0, uint64_t argument1) {
    return (int64_t)p_ui_memory_allocate(CODE(code), allocator, pool, kind, size, alignment, argument0, argument1);
}
static void ui_memory_free(void *code, void *allocator, void *pool, int64_t offset, int32_t kind, uint64_t argument0, uint64_t argument1) {
    p_ui_memory_free(CODE(code), allocator, pool, offset, kind, argument0, argument1);
}
static void ui_texture_register(void *code, void *registrar, void *slot, const void *view) { p_ui_texture_register(CODE(code), registrar, slot, view); }
static int32_t font_sheet_unit(void *code, const void *sheet) { return (int32_t)p_font_sheet_unit(CODE(code), sheet); }
static uint32_t vfx_object_call_command(void *code, void *object, void *command, void *argument, void *info) {
    return p_vfx_object_call_command(CODE(code), object, command, argument, info);
}
static void vfx_object_find_float(void *code, void *object, const float **out, const char *name, uint64_t length) {
    p_vfx_object_find_float(CODE(code), object, out, name, length);
}
static void *vfx_object_find(void *code, void *object, void *info) { return GP(p_vfx_object_find(CODE(code), object, info)); }
/* (answers kept for libs' version, by the function that is asked: the check of vfx_set_create) */
static _Thread_local struct { int n, next; struct { uint64_t object, code, answer; } kept[4]; } t_answers;
static void add_answer(uint64_t object, uint32_t slot, uint64_t answer) {
    t_answers.kept[t_answers.n].object = object;
    t_answers.kept[t_answers.n].code = G64(G64(object) + slot);
    t_answers.kept[t_answers.n++].answer = answer;
}
static uint64_t vfx_object_query(void *code, const void *object, uint64_t a, uint64_t b, uint64_t c) {
    if (t_answers.next < t_answers.n && t_answers.kept[t_answers.next].code == CODE(code) &&
        t_answers.kept[t_answers.next].object == (uint64_t)(uintptr_t)object) return t_answers.kept[t_answers.next++].answer;
    return p_vfx_object_query(CODE(code), object, a, b, c);
}
static int32_t vfx_renderer_count(void *code, void *renderer, int32_t count, void *info) { return (int32_t)p_vfx_renderer_count(CODE(code), renderer, count, info); }
static void vfx_primitive_bind(void *code, void *primitive, void *command, int32_t index, void *info) {
    p_vfx_primitive_bind(CODE(code), primitive, command, index, info);
}
static void vfx_primitive_draw(void *code, void *primitive, void *command, int32_t instances, int32_t base, void *info) {
    p_vfx_primitive_draw(CODE(code), primitive, command, instances, base, info);
}
static void vfx_pass_draw(void *code, void *command, void *arguments) { p_vfx_pass_draw(CODE(code), command, arguments); }
static void vfx_particle_sort(void *code, void *entries, int32_t *count, void *arguments) { p_vfx_particle_sort(CODE(code), entries, count, arguments); }
static float vfx_draw_key(void *code, void *set, const void *arguments) { return p_vfx_draw_key(CODE(code), set, arguments); }
static void vfx_bind(void *code, void *system, void *camera) { p_vfx_bind(CODE(code), system, camera); }
static uint32_t layer_step_count(void *code, void *layer) { return p_layer_step_count(CODE(code), layer); }
static uint64_t layer_step_name(void *code, void *layer, int32_t step) { return p_layer_step_name(CODE(code), layer, step); }
static uint32_t layer_step_test(void *code, void *layer, int32_t step) { return p_layer_step_test(CODE(code), layer, step); }
static uint32_t layer_keeps_target(void *code, void *layer) { return p_layer_keeps_target(CODE(code), layer); }
static void layer_step_event(void *code, void *layer, void *step) { p_layer_step_event(CODE(code), layer, step); }
static void layer_item_event(void *code, void *layer, void *step, void *item) { p_layer_item_event(CODE(code), layer, step, item); }
static void layer_item_draw(void *code, void *object, void *step) { p_layer_item_draw(CODE(code), object, step); }
static void block_bind_stage(void *code, const void *block, void *cmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size) {
    p_block_bind_stage(CODE(code), block, cmd, stage, slot, address, size);
}
static void render_target_update(void *code, void *target) { p_render_target_update(CODE(code), target); }
static void render_buffer_begin(void *code, void *buffer, void *holder) { p_render_buffer_begin(CODE(code), buffer, holder); }
static uint32_t demo_is_ending(void *code, void *sequence) { return p_demo_is_ending(CODE(code), sequence); }
static uint32_t smaa_output_is_ready(void *code, void *object) { return p_smaa_output_is_ready(CODE(code), object); }
static uint32_t cube_filter_curve_is_on(void *code, const void *curve) { return p_cube_filter_curve_is_on(CODE(code), curve); }
static void cube_filter_curve(void *code, float value, const void *curve, float *result) { p_cube_filter_curve(CODE(code), value, curve, result); }
static void smaa_output_draw(void *code, void *object, void *holder, void *input) { p_smaa_output_draw(CODE(code), object, holder, input); }
GUEST_FN_PTR(p_storage_block_flush, none, as(x0, const void *, block), as(x1, void *, holder), as(w2, uint32_t, unk));
static void storage_block_flush(void *code, const void *block, void *holder, uint32_t unk) { p_storage_block_flush(CODE(code), block, holder, unk); }
GUEST_FN_PTR(p_decal_item_begin, none, as(x0, void *, item));
GUEST_FN_PTR(p_decal_item_draw, none, as(x0, void *, item), as(x1, void *, holder), as(x2, void *, buffer), as(x3, const void *, viewport));
static void decal_item_begin(void *code, void *item) { p_decal_item_begin(CODE(code), item); }
static void decal_item_draw(void *code, void *item, void *holder, void *buffer, const void *viewport) { p_decal_item_draw(CODE(code), item, holder, buffer, viewport); }
GUEST_FN_PTR(p_block_shape_write, none, as(x0, const void *, shape), as(x1, const void *, block), as(w2, uint32_t, element));
GUEST_FN_PTR(p_water_model_world_matrix, none, as(x0, const void *, model), as(x1, void *, matrix), as(x2, const void *, post));
GUEST_FN_PTR(p_env_object_block_data, w0, as(x0, void *, object), as(x1, void *, data));
GUEST_FN_PTR(p_scene_light_is_gathered, w0, as(x0, const void *, light));
GUEST_FN_PTR(p_scene_light_for_each, none, as(x0, void *, list), as(x1, const void *, callback));
GUEST_FN_PTR(p_release_filter_accepts, w0, as(x0, const void *, filter), as(x1, const void *, resource));
GUEST_FN_PTR(p_stage_name_seed, x0, as(x0, const void *, param));
static uint32_t scene_light_is_gathered(void *code, const void *light) { return p_scene_light_is_gathered(CODE(code), light); }
static void scene_light_for_each(void *code, void *list, const void *callback) { p_scene_light_for_each(CODE(code), list, callback); }
static int32_t env_object_block_data(void *code, void *object, void *data) { return (int32_t)p_env_object_block_data(CODE(code), object, data); }
static uint32_t release_filter_accepts(void *code, const void *filter, const void *resource) { return p_release_filter_accepts(CODE(code), filter, resource) & 1; }
static uint64_t stage_name_seed(void *code, const void *param) { return p_stage_name_seed(CODE(code), param); }
static void block_shape_write(void *code, const void *shape, const void *block, uint32_t element) { p_block_shape_write(CODE(code), shape, block, element); }
static void water_model_world_matrix(void *code, const void *model, void *matrix, const void *post) { p_water_model_world_matrix(CODE(code), model, matrix, post); }
GUEST_FN_PTR(p_foliage_object_is_ready, w0, as(x0, const void *, object));
GUEST_FN_PTR(p_foliage_object_dispatch, none, as(x0, void *, object), as(x1, void *, holder), as(x2, void *, view));
static uint32_t foliage_object_is_ready(void *code, const void *object) { return p_foliage_object_is_ready(CODE(code), object); }
static void foliage_object_dispatch(void *code, void *object, void *holder, void *view) { p_foliage_object_dispatch(CODE(code), object, holder, view); }
GUEST_FN_PTR(p_query_test, w0, as(x0, const void *, query), as(x1, const void *, view));
GUEST_FN_PTR(p_query_program, x0, as(x0, const void *, query));
GUEST_FN_PTR(p_query_bind, none, as(x0, const void *, query), as(x1, void *, holder), as(x2, const void *, view));
GUEST_FN_PTR(p_query_draw, none, as(x0, const void *, query), as(x1, void *, holder), as(x2, const void *, objects), as(w3, int32_t, index));
static uint32_t query_test(void *code, const void *query, const void *view) { return p_query_test(CODE(code), query, view); }
static const void *query_program(void *code, const void *query) { return (const void *)p_query_program(CODE(code), query); }
static void query_bind(void *code, const void *query, void *holder, const void *view) { p_query_bind(CODE(code), query, holder, view); }
static void query_draw(void *code, const void *query, void *holder, const void *objects, int32_t index) { p_query_draw(CODE(code), query, holder, objects, index); }
GUEST_FN_PTR(p_storage_block_barrier, none, as(x0, void *, block), as(x1, void *, holder), as(x2, const void *, option));
static void storage_block_barrier(void *code, void *block, void *holder, const void *option) { p_storage_block_barrier(CODE(code), block, holder, option); }
static void lens_flare_draw(void *code, void *flare, void *holder, uint32_t view, void *buffer, const void *viewport, const void *flare_view, void *occlusion) {
    p_lens_flare_draw(CODE(code), flare, holder, view, buffer, viewport, flare_view, occlusion);
}
static uint32_t is_depth_of_field_wanted(void) { return setting_bool(SET_DEPTH_OF_FIELD) ? 1 : 0; }
static uint32_t is_bloom_wanted(void) { return setting_bool(SET_BLOOM) ? 1 : 0; }
static uint64_t runtime_cast(void *code, void *object, const void *type) { return p_runtime_cast(CODE(code), object, type); }
static void render_buffer_end(void *code, void *buffer, void *holder) { p_render_buffer_end(CODE(code), buffer, holder); }
static void profiler_end(void *code, void *profiler, uint32_t core) { p_profiler_end(CODE(code), profiler, core); }
static void work_item_camera(void *code, void *item, void *view) { p_work_item_camera(CODE(code), item, view); }
static void listener_view_event(void *code, void *l, uint32_t event, void *pipeline, void *view) {
    p_listener_view_event(CODE(code), l, event, pipeline, view);
}
static void listener_step(void *code, void *l, void *holder, uint32_t phase, void *pipeline, void *view) {
    p_listener_step(CODE(code), l, holder, phase, pipeline, view);
}
static void listener_draw(void *code, void *l, void *holder, uint32_t point, void *pipeline, void *view) {
    p_listener_draw(CODE(code), l, holder, point, pipeline, view);
}
static void listener_draw_end(void *code, void *l, void *holder, uint32_t point, void *pipeline, void *view) {
    p_listener_draw_end(CODE(code), l, holder, point, pipeline, view);
}
static void listener_camera_written(void *code, void *l, void *view, void *pipeline) { p_listener_camera_written(CODE(code), l, view, pipeline); }
static uint64_t heap_allocate(void *code, void *heap, uint64_t size, int32_t alignment) { return p_heap_allocate(CODE(code), heap, size, alignment); }
static void shape_item_draw(void *code, const void *item, void *context, uint32_t lod, uint32_t flags) {
    p_shape_item_draw(CODE(code), item, context, lod, flags);
}
static void depth_target_changed(void *code, void *target) { p_depth_target_changed(CODE(code), target); }
static uint32_t shadow_entry_kind(void *code, const void *object) { return p_shadow_entry_kind(CODE(code), object); }
float oot_sun_shadow_scale(void);   /* graphics.c */
static uint32_t is_checking(void) { return spine_check_control() == 1 && spine_check_mode() == SPINE_CHECK_OFF; }
extern volatile int hos_fixed_resolution, hos_dynres_runs;   /* (frame_rate.c) */
extern volatile uint32_t hos_fixed_scale_bits;
static float fixed_render_scale(void) {
    float f;
    const uint32_t u = hos_fixed_scale_bits;
    memcpy(&f, &u, 4);
    return hos_fixed_resolution ? f : 0.0f;
}
static void dynamic_resolution_ran(void) { hos_dynres_runs++; }
uint64_t oot_picture_size(void), oot_window_frame_size(void);   /* oot_probes.c */
static uint64_t picture_size(void) { return oot_picture_size(); }
uint32_t oot_display_refresh(uint64_t config);
int oot_frame_refresh(int set);
static uint32_t display_refresh_wanted(void *settings) { return oot_display_refresh(ARG(settings)); }
static uint64_t window_frame_size(void) { return oot_window_frame_size(); }
static float sun_shadow_scale(void) { return oot_sun_shadow_scale(); }
static void shape_item_prepare(void *code, const void *item) { p_shape_item_prepare(CODE(code), item); }
static void model_item_draw(void *code, void *model, uint32_t kind, void *context) { p_model_item_draw(CODE(code), model, kind, context); }
static void vfx_item_before(void *code, void *holder, void *views, const void *pass, uint32_t view, void *context) {
    p_vfx_item_before(CODE(code), holder, views, pass, view, context);
}
static void *env_object_cast(void *code, const void *object, const void *type) { return GP(p_env_object_cast(CODE(code), object, type)); }
static uint32_t unit_shape_count(void *code, const void *unit) { return p_unit_shape_count(CODE(code), unit); }
static float projection_value(void *code, const void *projection) { return p_projection_value(CODE(code), projection); }
static void delegate_invoke(void *code, const void *delegate, const void *argument) { p_delegate_invoke(CODE(code), delegate, argument); }
static uint32_t delegate_is_bound(void *code, const void *delegate) { return p_delegate_is_bound(CODE(code), delegate); }
static int32_t flag_object_count(void *code, const void *object) { return (int32_t)p_flag_object_count(CODE(code), object); }
/* (while libs' version is compared, the game's has updated the object already) */
static void foliage_object_update(void *code, void *object, uint32_t view) {
    if (!spine_check_state_is_second()) p_foliage_object_update(CODE(code), object, view);
}
static const void *wind_source_wind(void *code, const void *source, int32_t index) { return GP(p_wind_source_wind(CODE(code), source, index)); }
static uint32_t depth_listener_is_set(void *code, void *listener) { return p_depth_listener_is_set(CODE(code), listener); }
/* (while libs' version is compared, the game's has told the listener already) */
static void depth_listener_tell(void *code, void *listener, void *event) {
    if (!spine_check_state_is_second()) p_depth_listener_tell(CODE(code), listener, event);
}
static void cube_listener_call(void *code, void *listener, void *holder, void *event) { p_cube_listener_call(CODE(code), listener, holder, event); }
static void cube_target_set(void *code, void *target, const void *texture) { p_cube_target_set(CODE(code), target, texture); }
static void camera_matrix_update(void *code, void *camera, void *matrix) { p_camera_matrix_update(CODE(code), camera, matrix); }
static void *settings_cast(void *code, void *target, const void *type) { return (void *)p_settings_cast(CODE(code), target, type); }
static uint32_t block_alignment(void *code, const void *block) { return p_block_alignment(CODE(code), block); }

/* ---- the operating system, and the renderer */
static void check_shape(const char *name) { spine_check_shape(name); }
static void lock_mutex(void *m) {
    if (spine_check_skips_mutex(m)) return;
    call_host(imp__ZN2nn2os9LockMutexEPNS0_9MutexTypeE, (uint64_t[]){ARG(m)}, 1); }
static uint32_t try_lock_mutex(void *m) {
    if (spine_check_skips_mutex(m)) return 1;
    return (uint32_t)call_host(imp__ZN2nn2os12TryLockMutexEPNS0_9MutexTypeE, (uint64_t[]){ARG(m)}, 1) & 1;
}
static void unlock_mutex(void *m) {
    if (spine_check_skips_mutex(m)) return;
    call_host(imp__ZN2nn2os11UnlockMutexEPNS0_9MutexTypeE, (uint64_t[]){ARG(m)}, 1); }
/* (the SDK's waits for a value: the game's threads wait with the same) */
GUEST_FN(0x85786980, x0, std_libcpp_atomic_monitor, as(x0, const void *, value));
GUEST_FN(0x857869d0, none, std_libcpp_atomic_wait, as(x0, const void *, value), as(x1, uint64_t, monitor));
GUEST_FN(0x85786920, none, std_cxx_atomic_notify_all, as(x0, const void *, value));
static uint64_t atomic_monitor(const void *value) { return std_libcpp_atomic_monitor(value); }
static void atomic_wait(const void *value, uint64_t monitor) { std_libcpp_atomic_wait(value, monitor); }
static void atomic_notify_all(const void *value) { std_cxx_atomic_notify_all(value); }
static void yield_thread(void) { call_host(imp__ZN2nn2os11YieldThreadEv, NULL, 0); }
static void *thread_value(uint32_t slot) {
    const uint64_t v = hos_tls_value(slot);
    return v ? GP(v) : NULL;
}
uint32_t hos_frame_whole_of(uint64_t at, float amount);   /* frame_counters.c */
static uint32_t whole_frames(const void *counter, float frames) { return hos_frame_whole_of(ARG(counter), frames); }
static uint64_t system_tick(void) { return hos_ticks(); }
static uint32_t worker_index(void) {   /* (the engine's: its TLS slot's value - 1, else the core) */
    const uint64_t v = hos_tls_value(g_worker_tls_slot);
    return v ? (uint32_t)(v - 1) : (uint32_t)hos_current_core(0);
}
void hos_oot_save_picture_viewport(int32_t *x, int32_t *y, uint32_t *width, uint32_t *height);   /* oot_probes.c */
static void adjust_viewport(int32_t *x, int32_t *y, uint32_t *width, uint32_t *height) { hos_oot_save_picture_viewport(x, y, width, height); }
const hr_host_api *frame_spine_any(void);
/* The transient textures. Who places and parks them is fixed for the whole run:
   - hr.spine on: libs (agl_DynamicTexturePlaces.h), also for the game's code, whose calls the patches of dta_alloc and
     dta_free (frame_spine_draw.c) lead to libs' allocator, also inside a checked function's game version;
   - hr.spine off: rt_slots.c, through target_patch (patches.h). With libs' none of its functions does anything. */
void imp__ZN2nn2os28IsMutexLockedByCurrentThreadEPKNS0_9MutexTypeE(Ctx *c);   /* nn_os_sync.c */
uint64_t nvn_virtual_pool_tail(void);                                         /* nvn_native.c */
static uint32_t is_mutex_held(void *m) {
    return call_host(imp__ZN2nn2os28IsMutexLockedByCurrentThreadEPKNS0_9MutexTypeE, (uint64_t[]){ARG(m)}, 1) != 0;
}
static uint32_t park_frames(void) {
    const int v = (int)setting_int(SET_RT_PARK_FRAMES);
    return v > 0 ? (uint32_t)v : 1;
}
static uint32_t park_fill(void) {
    const int v = (int)setting_int(SET_RT_PARK_FILL);
    return v > 0 ? (uint32_t)v : 100;
}
/* (twice the game's pool, whose textures share memory where the slots do not, and at least 512 MB; nothing else lies in the
   pool's tail) */
static uint64_t transient_range_size(uint64_t pool_size) {
    const uint64_t setting = (uint64_t)setting_int(SET_RT_SLOTS_MB) << 20, least = 512ull << 20, tail = nvn_virtual_pool_tail();
    const uint64_t size = setting ? setting : pool_size * 2 > least ? pool_size * 2 : least;
    return size < tail ? size : tail;
}
static uint64_t virtual_pool_range(const void *pool, uint64_t *size) {
    const nvn_pool *p = pool;
    if (p->magic != NVN_MAGIC('P', 'O', 'O', 'L') || p->mem) return 0;
    *size = p->size;
    return p->gpu;
}
static uint32_t transient_pool(uint64_t begin, uint64_t end) {
    const int made = rx_direct()->transient_pool(begin, end);
    hos_log("transient textures: libs places them at %#llx..%#llx%s", (unsigned long long)begin, (unsigned long long)end,
            made ? "" : ": the back end made no pool, they stay in the game's");
    return made != 0;
}
static uint64_t transient_image_need(uint32_t target, uint32_t format, uint32_t samples, uint32_t width, uint32_t height, uint32_t depth,
                                     uint32_t levels, uint64_t *alignment) {
    nvn_texdesc d = {0};
    d.target = (int)target, d.format = (int)format, d.samples = samples ? (int)samples : 1;
    d.width = width, d.height = height, d.depth = depth, d.levels = levels;
    return rx_direct()->image_need(&d, alignment);
}
static void transient_slot(uint64_t address, uint64_t size) { rx_direct()->transient_slot(address, size); }
static void transient_outside(const char *name, uint32_t width, uint32_t height, uint64_t size) {
    char w[160];
    snprintf(w, sizeof w, "%.60s %ux%u, %llu KB", name ? name : "?", width, height, (unsigned long long)(size >> 10));
    rx_direct()->host_event("a transient target placed outside the slots", w);
}
static void target_given(const void *texture, uint64_t address) {
    const nvn_tex *t = texture;
    if (t->magic == NVN_MAGIC('T', 'E', 'X', 0) && t->serial && t->gpu == address) rx_direct()->target_given(t);
}
static _Thread_local int tl_allocating;   /* (libs' allocator runs on this thread) */
int dta_allocating(void) { return tl_allocating; }
uint64_t dta_alloc_libs(const hr_host_api *api, uint64_t caller, uint64_t dta, uint64_t holder, uint64_t desc, uint64_t flags) {
    tl_allocating = 1;
    void *entry = api->spine_dta_alloc(GP(dta), GP(holder), GP(desc), (uint32_t)flags, caller);
    tl_allocating = 0;
    return ARG(entry);
}
/* A texture of a place both the game's code and libs' allocate at: libs' allocator knows it by the game's return address and
   the address of its name, so both take the same memory */
static const struct { uint64_t lr, name; } s_texture_places[] = {
#define TEXTURE_PLACE(id, lr, name) {lr, name},
    SPINE_TEXTURE_PLACES(TEXTURE_PLACE)
#undef TEXTURE_PLACE
};
enum {
#define TEXTURE_PLACE(id, ...) SPINE_PLACE_##id,
    SPINE_TEXTURE_PLACES(TEXTURE_PLACE)
#undef TEXTURE_PLACE
};
enum {
#define TEXTURE_PLACE(id) ENGINE_PLACE_##id,
    ENGINE_TEXTURE_PLACE_LIST(TEXTURE_PLACE)
#undef TEXTURE_PLACE
};
#define TEXTURE_PLACE(id) _Static_assert((int)SPINE_PLACE_##id == (int)ENGINE_PLACE_##id, #id);
ENGINE_TEXTURE_PLACE_LIST(TEXTURE_PLACE)
#undef TEXTURE_PLACE
static void *dta_alloc_at(uint32_t place, void *dta, void *holder, const void *desc, uint32_t flags) {
    uint64_t named[7];   /* (the descriptor: its first word is the name) */
    memcpy(named, desc, sizeof named);
    named[0] = hos_img_addr(s_texture_places[place].name);   /* (the image is relocated; the return address is not) */
    return GP(dta_alloc_libs(frame_spine_any(), s_texture_places[place].lr, ARG(dta), ARG(holder), ARG(named), flags));
}
static uint32_t local_shadow_rounding(void) { return (uint32_t)setting_int(SET_RT_QUANT); }
static float local_shadow_scale(void) { return oot_local_shadow_scale(); }
static void dta_free(void *dta, void *texture) { frame_spine_any()->spine_dta_free(dta, texture); }
static void name_layer_list(void) {
    if (spine_check_mode() != SPINE_CHECK_DRY) gpu_name_next_list(GPU_LIST_LAYER, 0);
}
void job_sync_place(uint64_t view, uint64_t drawctx);   /* job_sync.c */
uint32_t job_sync_keep_wait(uint64_t cmd, uint64_t event, uint32_t mode, uint32_t value);
uint32_t job_sync_keep_barrier(uint64_t cmd, uint32_t bits);
static uint32_t job_keep_wait(void *cmd, const void *event, uint32_t mode, uint32_t value) { return job_sync_keep_wait(ARG(cmd), ARG(event), mode, value); }
static uint32_t job_keep_barrier(void *cmd, uint32_t bits) { return job_sync_keep_barrier(ARG(cmd), bits); }
static void job_work_place(const void *record, void *holder) { job_sync_place(ARG(record), ARG(holder)); }
void passes_inline_note(uint64_t key, uint64_t drawctx, int is_view_pass);   /* passes.c */
static void inline_pass_note(const void *key, void *holder, uint32_t is_view_pass) { passes_inline_note(ARG(key), ARG(holder), (int)is_view_pass); }
void ndsr_network_run_by_hand(uint64_t net, uint64_t cmd, uint64_t block);   /* ndsr.c's row in the game's function */
static void upscale(void *network, void *commands, const void *arguments) { ndsr_network_run_by_hand(ARG(network), ARG(commands), ARG(arguments)); }
static void name_compute_list(void) {   /* (list_kinds.c's row in the game's function) */
    if (spine_check_mode() != SPINE_CHECK_DRY) gpu_name_next_list(GPU_LIST_COMPUTE, 0);
}
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 100 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}
static void count_step(int32_t step) {
    static volatile int32_t n[10];
    static const char *const names[10] = {"step 0", "step 1", "step 2", "step 3", "step 4", "step 5", "step 6", "step 7", "step 8", "step 9"};
    if (step >= 0 && step < 10) count_call(&n[step], names[step]);
}
static void name_job_list(const void *record) {   /* (list_kinds.c's and eng_jobs.c's rows in the game's function) */
    if (spine_check_mode() == SPINE_CHECK_DRY) return;
    gpu_name_next_list(GPU_LIST_JOB, 0);
    eng_jobs_set_view(CODE(record));
}
static void fatal(const char *message) { hos_fatal(NULL, "frame spine: %s", message); }

#define CALL_FIELD(result, name, parameters) result(*name) parameters;
struct spine_calls { ENGINE_FUNCTION_LIST(CALL_FIELD) ENGINE_VIRTUAL_LIST(CALL_FIELD) ENGINE_SYSTEM_LIST(CALL_FIELD) };
#define CALL_ENTRY(result, name, parameters) .name = name,
static const spine_calls s_calls = {ENGINE_FUNCTION_LIST(CALL_ENTRY) ENGINE_VIRTUAL_LIST(CALL_ENTRY) ENGINE_SYSTEM_LIST(CALL_ENTRY)};

#define ADDRESS_FIELD(name) void *name;
struct spine_addresses { ENGINE_ADDRESS_LIST(ADDRESS_FIELD) ENGINE_OBJECT_LIST(ADDRESS_FIELD) void *image_begin, *image_end, *shadow_bias, *debug_shape_draw, *vfx_bind_function, *static_shadow_bias; };

/* ---- the patches inside functions that libs replaces: they do not run with hr.spine (logged once at start) */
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
    {0x80ea2f30, 104, "display_base_resolution"}, {0x831f41d0, 81, "dynres_fixed_flag"}, {0x831f3200, 1010, "scene_resolution_update"}, {0x806702e0, 341, "display_scale_mode_select"}, {0x806668b0, 282, "frame_list_end_submit"}, {0x834c0540, 70, "holder_submit"}, {0x8007de00, 251, "job_gpu_sync"}, {0x83539880, 68, "layer_lists_submit"}, {0x80527f00, 306, "frame_submit_queues"}, {0x8114c5e0, 23, "display_frame_max_size"},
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
    {0x80669460, "libs' SunShadowQuality"}, {0x80ea2508, "libs' SunShadowQuality"}, {0x80825bcc, "libs' ResolutionControl"}, {0x80826420, "libs' ResolutionControl"}, {0x8027176c, "upscale"}, {0x80101ec0, "libs' BindInheritedStorages"}, {0x8027e6dc, "is_bloom_wanted"}, {0x8027f578, "is_depth_of_field_wanted"},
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

static const hr_host_api *m_spine;
static void spine_start(void *arg) {
    (void)arg;
    const hr_host_api *api = setting_int(SET_HR_SPINE) ? hr_host_table() : NULL;
    if (api) {
        static spine_addresses a;
#define ADDRESS_OF_SLOT(name) a.name = *(void **)IMG_PTR(SPINE_AT_##name);
#define ADDRESS_OF_OBJECT(name) a.name = IMG_PTR(SPINE_AT_##name);
        ENGINE_ADDRESS_LIST(ADDRESS_OF_SLOT)
        ENGINE_OBJECT_LIST(ADDRESS_OF_OBJECT)
        a.image_begin = IMG_PTR(hos_image_base), a.image_end = IMG_PTR(hos_image_end), a.shadow_bias = (void *)CODE_PTR(f_draw_bias_per_shape), a.debug_shape_draw = (void *)CODE_PTR(f_debug_shape_draw), a.vfx_bind_function = (void *)CODE_PTR(f_vfx_gsys_bind), a.static_shadow_bias = (void *)CODE_PTR(f_static_shadow_bias);
        const uint32_t inlined = *(const uint32_t *)a.pInlineCommands;
        if (inlined)
            hos_fatal(NULL, "the translated frame: the game's NVN code writes command memory itself (g_84ca2dd8 is %u), which libs does not do. hr.spine=0 runs the game's own frame", inlined);
        api->spine_setup(&s_nvn, &s_calls, &a);
        log_lost_patches();
    }
    m_spine = api;
    hos_log("frame spine: %s", api ? "on" : "off");
}
static const hr_host_api *spine(void) {
    if (spine_check_control() == 2 ? spine_check_mode() != SPINE_CHECK_OFF : spine_check_control() != 3 && spine_check_mode() == SPINE_CHECK_GAME) return NULL;   /* (the game's version of a checked function runs whole) */
    static os_once once;
    os_once_run(&once, spine_start, NULL);
    return m_spine;
}
const hr_host_api *frame_spine(void) { return spine(); }
const hr_host_api *frame_spine_any(void) {   /* (also inside the game's version of a checked function) */
    spine();
    return m_spine;
}
const hr_host_api *frame_spine_started(void) { return m_spine; }   /* (without starting it) */
   /* (frame_spine_draw.c) */

/* (the functions the patches below may run through the calls; each game body has an indirect call, so any other is covered) */
PATCH_FUNC(0x807ccda0, word(0xd503237f), body(0x9e10d0677784fcca), aapcs, none, layer_lists_call_caller, orig, guest(0x834c0540, 0x835397a0, 0x83539880, 0x834bb8a0),
           sp, as(x0, display), as(x1, holder), as(w2, sorts)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, display, holder, sorts);
        return;
    }
    static volatile int32_t n;
    const int checked = spine_check_game("lists' call", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, display, holder, sorts);
        spine_check_dry();
    }
    count_call(&n, "layer_lists_call_caller");
    api->spine_layer_lists_sort_and_call(GP(display), GP(holder), (uint32_t)sorts);
    if (checked) spine_check_end();
}
PATCH_FUNC(0x802aba50, word(0x39540408), body(0x871bd514276c3178), aapcs, none, layer_lists_caller, orig, guest(0x834c0540, 0x835397a0, 0x83539880, 0x834bb8a0, 0x83563500, 0x835632e0, 0x802abb40),
           sp, as(x0, renderer), as(x1, holder), as(w2, display)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, renderer, holder, display);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_lists_caller");
    api->spine_layer_lists_caller(GP(renderer), GP(holder), (uint32_t)display);
}
PATCH_FUNC(0x80271be0, word(0xd503237f), body(0x5124aa39cbfb3e45), aapcs, none, pass_smaa_edge, orig, guest(0x815020a0, 0x8093dc50, 0x80c49380, 0x83558ab0),
           sp, as(x0, smaa), as(x1, holder), as(x2, color), as(x3, size), as(x4, output), as(x5, offset), as(w6, flags)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, smaa, holder, color, size, output, offset, flags);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_smaa_edge");
    const int alternate = spine_alternate_begin("pass_smaa_edge");
    if (alternate == 1) guest_orig(orig, smaa, holder, color, size, output, offset, flags);
    else api->spine_smaa(GP(smaa), GP(holder), GP(color), size, GP(output), offset, (uint32_t)flags);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x81291e00, word(0xd503237f), body(0xa41a370c7a199691), aapcs, w0, vfx_particle_draw, orig, sp, as(x0, renderer), as(x1, command), as(x2, info)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) return guest_orig(orig, renderer, command, info);
    static volatile int32_t n;
    count_call(&n, "vfx_particle_draw");
    return api->spine_vfx_particle_draw(GP(renderer), GP(command), GP(info));
}
PATCH_FUNC(0x805e5a30, word(0xb940a848), body(0x15669928f27c9d15), aapcs, w0, vfx_renderer_setup, orig, sp, as(x0, command), as(x1, renderer), as(x2, info)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) return guest_orig(orig, command, renderer, info);
    static volatile int32_t n;
    count_call(&n, "vfx_renderer_setup");
    return api->spine_vfx_renderer_setup(GP(renderer), GP(command), GP(info));
}
/* (libs' own draws bind without it: for the game's callers) */
PATCH_FUNC(0x80101ec0, word(0xd503237f), body(0xdc8f8fc8c6320e7d), aapcs, none, sysbind_system, orig, sp, as(x0, camera)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, camera);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "sysbind_system");
    const int alternate = spine_alternate_begin("sysbind_system");
    if (alternate == 1) guest_orig(orig, camera);
    else api->spine_vfx_system_bind(GP(camera));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x802715b0, word(0xd503237f), body(0x3e361ef98bdb6590), aapcs, none, pass_smaa_output, orig, guest(0x815020a0, 0x80271a60, 0x81502210, 0x815022c0, 0x8093dc50, 0x80c49380, 0x83558ab0),
           sp, as(x0, smaa), as(x1, holder), as(x2, color), as(x3, size), as(x4, output), as(x5, outputSize), as(x6, viewSize)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, smaa, holder, color, size, output, outputSize, viewSize);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_smaa_output");
    const int alternate = spine_alternate_begin("pass_smaa_output");
    if (alternate == 1) guest_orig(orig, smaa, holder, color, size, output, outputSize, viewSize);
    else api->spine_smaa_upscaled(GP(smaa), GP(holder), GP(color), size, GP(output), outputSize, viewSize);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x802650f0, word(0x39406008), body(0x93afb9986c068097), aapcs, none, pass_ui_layer_b, orig, guest(0x8025dae0, 0x802801f0), sp, as(x0, step)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, step);
        return;
    }
    static volatile int32_t n;
    const int checked = spine_check_game("layer target", 0, G64(step + 8), 0, 0);
    const uint8_t begun = *(const uint8_t *)GP(step + 0x18);
    if (checked) {
        guest_orig(orig, step);
        *(uint8_t *)GP(step + 0x18) = begun;
        spine_check_dry();
    }
    count_call(&n, "pass_ui_layer_b");
    api->spine_layer_target_begin(GP(step));
    if (checked) spine_check_end();
}
PATCH_FUNC(0x802abe30, word(0x3941b408), body(0xf34211161d4277bf), aapcs, none, pass_copy_aa, orig, guest(0x8353a610, 0x802a6d70, 0x8025dae0, 0x802801f0),
           sp, as(x0, pass), as(x1, holder), as(x2, input)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pass, holder, input);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_copy_aa");
    const int alternate = spine_alternate_begin("pass_copy_aa");
    if (alternate == 1) guest_orig(orig, pass, holder, input);
    else api->spine_tone_mapping(GP(pass), GP(holder), GP(input));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x802a7380, word(0x39406008), body(0x37a1c636e3b6e267), aapcs, none, pass_scene_source_draw, orig, guest(0x8353a610),
           sp, as(x0, source), as(x1, holder), as(w2, view_slot), as(x3, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, source, holder, view_slot, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_802a7380");
    const int alternate = spine_alternate_begin("f_802a7380");
    if (alternate == 1) guest_orig(orig, source, holder, view_slot, view);
    else api->spine_scene_source_draw(GP(source), GP(holder), (uint32_t)view_slot, GP(view));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x802a54e0, word(0x39406008), body(0xa24fcf6ba2b76e6a), aapcs, none, pass_fog_type3, orig, sp, as(x0, source), as(x1, holder), as(w2, view_slot), as(x3, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, source, holder, view_slot, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_fog_type3");
    const int alternate = spine_alternate_begin("pass_fog_type3");
    if (alternate == 1) guest_orig(orig, source, holder, view_slot, view);
    else api->spine_fog_reduced(GP(source), GP(holder), (uint32_t)view_slot, GP(view));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8065fa70, word(0xb9400808), body(0x9d75198ce01abbd9), aapcs, none, pass_scene_dispatch, orig, guest(0x8353a610),
           sp, as(x0, pass), as(x1, holder), as(x2, config)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pass, holder, config);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_scene_dispatch");
    const int alternate = spine_alternate_begin("pass_scene_dispatch");
    if (alternate == 1) guest_orig(orig, pass, holder, config);
    else api->spine_scene_dispatch(GP(pass), GP(holder), GP(config));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8027c330, word(0xd503237f), body(0x93aac19729585dd9), aapcs, none, vfx_scene_method, orig, guest(0x812b9c10),
           sp, as(x0, view), as(x1, holder), as(x2, views), as(w3, method), as(w4, variation), as(x5, unk5), as(x6, context), as(w7, kind)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, view, holder, views, method, variation, unk5, context, kind);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "vfx_scene_method");
    api->spine_vfx_scene_method(GP(view), GP(holder), GP(views), method, variation, context ? GP(context) : NULL, kind);
}
/* (the effects' particles on the GPU: the emitters of the same scene differ from frame to frame, with the game's code too) */
PATCH_FUNC(0x80664210, word(0xd503237f), body(0x27917edbc2e52edd), aapcs, none, vfx_compute_unrecorded, orig, sp, as(x0, vfx), as(x1, holder), as(x2, view), as(x3, config),
           as(w4, point)) {
    const int paused = spine_alternate_pause("pass_scene_pipeline 0");
    guest_orig(orig, vfx, holder, view, config, point);
    if (paused) spine_alternate_resume();
}
PATCH_FUNC(0x81260fc0, word(0xbd40dc00), body(0xad40b66bb332ce26), aapcs, none, vfx_compute_2x1, orig, guest(0x81269c40, 0x812adce0, 0x812add60), sp, as(x0, emitter),
           as(x1, command), as(x2, info)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, emitter, command, info);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "vfx_compute_2x1");
    api->spine_vfx_compute(GP(emitter), GP(command), GP(info));
}
/* (an emitter's copy in an EmitterBuffer: the stride, the mapped address and the size of a copy) */
#define VFX_FLAG(a) (*(const uint8_t *)GP(a))
static void add_vfx_buffer(const char *name, uint64_t buffer, int32_t copy) {
    if (VFX_FLAG(buffer)) spine_check_state_add(name, G64(buffer + 0x20) + G64(buffer + 0x8) * copy, (uint32_t)G64(buffer + 0x30));
}
static void add_vfx_set_copies(uint64_t set, int32_t copy) {
    spine_check_state_add("the drawn emitters' count", set + 0x20, 4);
    spine_check_state_add("the drawn emitters", G64(set + 0xf0), 8 * G32(set + 0x24));
    for (uint32_t i = 0; i < G32(set + 0xc8); i++) {
        const uint64_t emitter = G64(G64(set + 0xc0) + 8 * i);
        if (VFX_FLAG(emitter + 0x24) != 1) continue;
        spine_check_state_add("an emitter's dirty ranges", emitter + 0x110, 0x18);
        spine_check_state_add("an emitter's time", G64(emitter + 0x108), 4);
        add_vfx_buffer("an emitter's values", emitter + 0x1b8, copy);
        if (G32(emitter + 0x20) == 1) add_vfx_buffer("an emitter's particles", emitter + 0x288, copy);
        add_vfx_buffer("an emitter's live list", emitter + 0x2e0, copy);
        if (VFX_FLAG(emitter + 0x4f0)) spine_check_state_add("an emitter's block", G64(emitter + 0x508) + G64(emitter + 0x520) * copy, 0x1d0);
    }
}
/* (what is made: the set, the lists and slots in its memory, the random numbers. libs gets the memory that the game's version
   got: the two heaps' answers are kept) */
extern uint32_t determinism_eset_seed(uint64_t eset, uint64_t res, uint32_t drawn);
static void add_vfx_made(uint64_t set) {
    const uint32_t count = G32(set + 0xc8);
    spine_check_state_add("a set's emitters", G64(set + 0xc0), 8 * count);
    spine_check_state_add("a set's draw order", G64(set + 0xd8), 8 * count);
    spine_check_state_add("a set's drawn emitters", G64(set + 0xf0), 8 * count);
    for (uint32_t i = 0; i < count; i++) {   /* (the slot's last word is not written) */
        spine_check_state_add("a set's slot", G64(set + 0x3f8) + 0x30 * i, 0x2c);
        spine_check_state_add("a new emitter", G64(G64(set + 0xc0) + 8 * i), 0xb50);
    }
}
static void clear_vfx_made(const uint64_t lists[4], uint32_t count) {
    for (int i = 0; i < 3; i++) memset(GP(lists[i]), 0xcd, 8 * count);
    for (uint32_t i = 0; i < count; i++) memset(GP(lists[3] + 0x30 * i), 0xcd, 0x2c);
}
PATCH_FUNC(0x8126f440, word(0xd503237f), body(0x3aa31e13389830ea), aapcs, w0, vfx_set_create, orig, guest(0x8125af80), sp, as(x0, set), as(x1, owner), as(w2, number), as(x3, info)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) return guest_orig(orig, set, owner, number, info);
    const int checked = spine_check_state_begin();
    uint32_t result = 0;
    if (checked) {
        const uint64_t context = G64(info), heap = G64(context + 0x38) + 8, gpu_heap = G64(context + 0x40);
        spine_check_state_add("a set", set, 0x4d0);
        spine_check_state_add("the random numbers", context + 0x8, 0x20);
        result = (uint32_t)guest_orig(orig, set, owner, number, info);
        if (result & 1) {
            const uint64_t lists[4] = {G64(set + 0xc0), G64(set + 0xd8), G64(set + 0xf0), G64(set + 0x3f8)};
            t_answers.n = 0;
            t_answers.next = 0;
            add_answer(heap, 0x18, G64(set + 0x3e8));
            if (VFX_FLAG(set + 0x410)) add_answer(gpu_heap, 0x10, G64(set + 0x4a0));
            if ((int32_t)G32(G64(owner + 0x48) + 0x5c) > 0) add_answer(gpu_heap, 0x10, G64(set + 0x388));
            add_vfx_made(set);
            spine_check_state_libs();
            /* (the state as it was does not have the lists: their places are the game's) */
            clear_vfx_made(lists, G32(G64(owner + 0x48) + 0x10));
        } else spine_check_state_libs();
    }
    const uint32_t libs = (uint32_t)api->spine_vfx_set_create(GP(set), GP(owner), number, GP(info)) & 1;
    if (libs) G32(set + 0x3b4) = determinism_eset_seed(set, owner, G32(set + 0x3b4));
    if (checked) {
        if (t_answers.next != t_answers.n) hos_log("spine check: effect set's making: %d of %d answers of the heaps used", t_answers.next, t_answers.n);
        t_answers.n = t_answers.next = 0;
        spine_check_state_end(libs == (result & 1) ? "effect set's making" : "effect set's making, another result");
    }
    return libs;
}
/* (a set's set-up: the set, its memory, its emitters with theirs, their part of the GPU's memory, the random numbers. The
   check runs the game's version first, so what is made elsewhere is made twice: buffers, and the objects of one module) */
static void add_vfx_set(uint64_t set, uint64_t info) {
    spine_check_state_add("a set", set, 0x4c8);
    spine_check_state_add("a set's info", info, 0x30);
    spine_check_state_add("a set's memory", G64(set + 0x4a8), (uint32_t)G64(set + 0x4b0));
    spine_check_state_add("a set's drawn emitters", G64(set + 0xd8), 8 * G32(set + 0xc8));
    spine_check_state_add("a set's slots", G64(set + 0x3f8), 0x30 * G32(set + 0xc8));
    for (uint32_t i = 0; i < G32(set + 0xc8); i++) {
        const uint64_t slot = G64(set + 0x3f8) + 0x30 * i, emitter = G64(G64(set + 0xc0) + 8 * i);
        spine_check_state_add("an emitter's memory", G64(slot), (uint32_t)G64(slot + 0x8));
        spine_check_state_add("an emitter's random numbers", G64(emitter + 0x68), 0x20);
    }
    if (VFX_FLAG(set + 0x410)) spine_check_state_add("a set's GPU memory", gfx_buffer_map(set + 0x430), (uint32_t)G64(set + 0x498));
}
/* (the renderers' modules, which they allocate) */
static void follow_vfx_set(uint64_t set) {
    for (uint32_t i = 0; i < G32(set + 0xc8); i++) {
        const uint64_t emitter = G64(G64(set + 0xc0) + 8 * i);
        if (VFX_FLAG(emitter + 0x24) != 1) continue;
        for (uint32_t k = 0; k < G32(emitter + 0x58); k++) {
            const uint64_t renderer = G64(G64(emitter + 0x50) + 8 * k);
            if (VFX_FLAG(renderer + 0x40) == 1) spine_check_state_follow("a renderer's module", renderer + 0x30, G32(renderer + 0x38));
        }
    }
}
PATCH_FUNC(0x8126f660, word(0xd503237f), body(0x4cd196115e77c5f1), aapcs, w0, vfx_set_init, orig, sp, as(x0, set), as(x1, info)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) return guest_orig(orig, set, info);
    const int checked = spine_check_state_begin();
    uint32_t result = 0;
    if (checked) {
        add_vfx_set(set, info);
        result = (uint32_t)guest_orig(orig, set, info);
        follow_vfx_set(set);
        spine_check_state_libs();
    }
    const uint32_t libs = (uint32_t)api->spine_vfx_set_init(GP(set), GP(info));
    if (checked) spine_check_state_end((libs & 1) == (result & 1) ? "effect set's set-up" : "effect set's set-up, another result");
    return libs;
}
/* (the emitters that start later) */
PATCH_FUNC(0x8126ff40, word(0xb9401c08), body(0x21596c1dffdd6914), aapcs, none, vfx_set_init_pending, orig, sp, as(x0, set), as(x1, info)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, set, info);
        return;
    }
    const int checked = (int32_t)G32(set + 0x1c) > 0 && spine_check_state_begin();
    if (checked) {
        add_vfx_set(set, info);
        guest_orig(orig, set, info);
        follow_vfx_set(set);
        spine_check_state_libs();
    }
    api->spine_vfx_set_init_pending(GP(set), GP(info));
    if (checked) spine_check_state_end("effect set's later set-up");
}
/* (a set's copies to the GPU's buffers in a frame; on the calculation's threads) */
PATCH_FUNC(0x81270c20, word(0x39406008), body(0x71939235155fbdc4), aapcs, none, vfx_set_write, orig, sp, as(x0, set), as(w1, copy), as(x2, info)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, set, copy, info);
        return;
    }
    const int checked = spine_check_state_begin();
    if (checked) {
        add_vfx_set_copies(set, (int32_t)copy);
        guest_orig(orig, set, copy, info);
        spine_check_state_libs();
    }
    api->spine_vfx_set_write(GP(set), copy, GP(info));
    if (checked) spine_check_state_end("effect set's copies");
}
PATCH_FUNC(0x802771e0, word(0xd503237f), body(0x6971fa34c437e371), aapcs, x0, pass_water_depth_copy, orig,
           guest(0x812b9c10, 0x801060f0, 0x80100210, 0x802798a0, 0x80078fc0, 0x8005ed00, 0x802737a0, 0x802731c0, 0x802a54e0, 0x8028a2a0),
           sp, as(x0, pass), as(x1, event)) {
    const hr_host_api *api = spine();
    const uint32_t *ev = GP(event);
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) return guest_orig(orig, pass, event);
    static volatile int32_t n;
    count_call(&n, "pass_water_depth_copy");
    static const char *const names[2][2] = {{"before_water", "before_water_free"}, {"after_water", "after_water_free"}};
    const int alternate = ev[7] <= 1 && ev[6] <= 1 ? spine_alternate_begin(names[ev[7]][ev[6]]) : 0;
    if (alternate == 1) guest_orig(orig, pass, event);
    else api->spine_before_water(GP(pass), GP(event));
    if (alternate) spine_alternate_end();
    return 1;
}
PATCH_FUNC(0x802b8eb0, word(0xd503237f), body(0x724e62f83681a277), aapcs, none, pass_sky_a, orig, guest(0x812b9c10),
           sp, as(x0, fluid), as(x1, holder), as(w2, slot), as(x3, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, fluid, holder, slot, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_sky_a");
    const int alternate = spine_alternate_begin("pass_sky_a");
    if (alternate == 1) guest_orig(orig, fluid, holder, slot, view);
    else api->spine_fluid_effects(GP(fluid), GP(holder), slot, GP(view), 1);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x802b8790, word(0xd503237f), body(0x3cb7bea45323569f), aapcs, none, pass_sky_b, orig, guest(0x812b9c10),
           sp, as(x0, fluid), as(x1, holder), as(w2, slot), as(x3, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, fluid, holder, slot, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_sky_b");
    const int alternate = spine_alternate_begin("pass_sky_b");
    if (alternate == 1) guest_orig(orig, fluid, holder, slot, view);
    else api->spine_fluid_effects(GP(fluid), GP(holder), slot, GP(view), 0);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x809edb50, word(0xd503237f), body(0x7196ec962997c078), aapcs, none, pass_copy_target, orig,
           sp, as(x0, from), as(x1, holder), as(x2, to)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, from, holder, to);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_copy_target");
    const int alternate = spine_alternate_begin("pass_copy_target");
    if (alternate == 1) guest_orig(orig, from, holder, to);
    else api->spine_copy_texture(GP(from), GP(holder), GP(to));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80364080, word(0x394ca008), body(0x7af5bc9a7e54a51c), aapcs, none, cull_gpu_dispatch, orig, guest(0x8353a610, 0x802a8fc0),
           sp, as(x0, cull), as(x1, holder), as(x2, input)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, cull, holder, input);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "cull_gpu_dispatch");
    const int alternate = spine_alternate_begin("cull_gpu_dispatch");
    if (alternate == 1) guest_orig(orig, cull, holder, input);
    else api->spine_gpu_cull(GP(cull), GP(holder), GP(input));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80279e10, word(0xd503237f), body(0xb0c0e39b27e118d2), aapcs, w0, scene_listener_draw, orig,
           guest(0x812b9c10, 0x802b9490, 0x801b1a30), sp, as(x0, scene), as(x1, event)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, scene, event);
    static volatile int32_t n;
    count_call(&n, "scene_listener_draw");
    /* (a check of its own for each phase and face of the two cubes that take turns) */
#define FACES(cube, phase) {"cube listener " cube " " phase " 0", "cube listener " cube " " phase " 1", "cube listener " cube " " phase " 2", \
                            "cube listener " cube " " phase " 3", "cube listener " cube " " phase " 4", "cube listener " cube " " phase " 5"}
#define PHASES(cube) {FACES(cube, "0"), FACES(cube, "1"), FACES(cube, "2")}
    static const char *const names[2][3][6] = {PHASES("a"), PHASES("b")};
#undef PHASES
#undef FACES
    const char *capture = (const char *)GP(*(const uint64_t *)GP(event + 8));   /* (agl::env::CubeCaptureEvent's) */
    const char *entry = (const char *)GP(*(const uint64_t *)(capture + 0x18));
    const char *unit = (const char *)GP(*(const uint64_t *)(entry + 0x160));
    const uint32_t face = *(const uint32_t *)(capture + 0x28), phase = *(const uint32_t *)(capture + 0x30), cube = *(const uint32_t *)(unit + 0x12c);
    const int isScene = *(const uint32_t *)GP(event + 0x10) == 0;
    const int alternate = isScene && cube < 2 && phase < 3 && face < 6 ? spine_alternate_begin(names[cube][phase][face]) : 0;
    if (alternate == 1) guest_orig(orig, scene, event);
    else api->spine_cube_face(GP(scene), GP(event));
    if (alternate) spine_alternate_end();
    return 1;
}
PATCH_FUNC(0x80663980, word(0x395c0008), body(0x59792c4d23d29662), aapcs, none, pass_stars, orig, guest(0x806699a0, 0x834c0e00, 0x806559e0),
           sp, as(x0, stars), as(x1, holder), as(x2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, stars, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_stars");
    const int alternate = spine_alternate_begin("pass_stars");
    if (alternate == 1) guest_orig(orig, stars, holder, view);
    else api->spine_stars(GP(stars), GP(holder), GP(view));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80660320, word(0xd503237f), body(0xe7d7c0e57dc380a1), aapcs, none, pass_scene_pipeline, orig,
           guest(0x80658660, 0x8025b910, 0x802b9490, 0x831fa8f0, 0x80669b80, 0x8028ca00, 0x806638b0, 0x8065f690, 0x8048d2f0, 0x83613830, 0x812b9c10, 0x83af0640, 0x807e5bb0, 0x802b8d70, 0x80067160, 0x831f4490, 0x806668b0, 0x80299510, 0x8028a2a0, 0x80664210, 0x80667d20, 0x80265350),
           sp, as(x0, scene), as(x1, event)) {
    const hr_host_api *api = spine();
    const uint32_t phase = *(const uint32_t *)((const char *)GP(event) + 0x18);
    if (!api) {
        guest_orig(orig, scene, event);
        return;
    }
    static const char *const names[] = {"pass_scene_pipeline 0", "pass_scene_pipeline 8", "pass_scene_pipeline 9", "pass_scene_pipeline 0x10",
                                        "pass_scene_pipeline 0xc"};
    const int which = phase == 0 ? 0 : phase == 8 ? 1 : phase == 9 ? 2 : phase == 0x10 ? 3 : phase == 0xc ? 4 : -1;
    static volatile int32_t n[5];
    if (which >= 0) count_call(&n[which], names[which]);
    const int alternate = which >= 0 ? spine_alternate_begin(names[which]) : 0;
    if (alternate == 1) guest_orig(orig, scene, event);
    else api->spine_scene_phase(GP(scene), GP(event));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x802740c0, word(0xd503237f), body(0xe8461870fd9b4123), aapcs, w0, pass_vrs_bilateral, orig,
           guest(0x8027c330), sp, as(x0, scene), as(x1, event)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, scene, event);
    static const char *const names[2][4] = {{"pass_vrs_bilateral 0", "pass_vrs_bilateral 1", "pass_vrs_bilateral 2", "pass_vrs_bilateral 3"},
                                            {"pass_vrs_bilateral second 0", "pass_vrs_bilateral second 1", "pass_vrs_bilateral second 2", "pass_vrs_bilateral second 3"}};
    static volatile int32_t n[2][4];
    const uint32_t *point = (const uint32_t *)((const char *)GP(event) + 0x18);   /* the phase and the kind */
    const int known = point[0] < 4 && point[1] < 2;
    if (known) count_call(&n[point[1]][point[0]], names[point[1]][point[0]]);
    const int alternate = known ? spine_alternate_begin(names[point[1]][point[0]]) : 0;
    if (alternate == 1) guest_orig(orig, scene, event);
    else api->spine_scene_end(GP(scene), GP(event));
    if (alternate) spine_alternate_end();
    return 1;
}
PATCH_FUNC(0x80697370, word(0xd503237f), body(0xd6b46ba6ed789985), aapcs, w0, pass_copy_color_buffer, orig,
           guest(
               0x80696910,
               0x80696dd0,
               0x80697170,
               0x80697ce0,
               0x80697e10,
               0x80697fd0,
               0x80698290,
               0x806986e0,
               0x801b1a30,
               0x831e4fe0,
               0x831f7f00,
               0x831fb660),
           sp, as(x0, pass), as(x1, event)) {
    const hr_host_api *api = spine();
    if (!api || api->spine_color_copy_capturing(GP(pass))) return guest_orig(orig, pass, event);
    static volatile int32_t n;
    count_call(&n, "pass_copy_color_buffer");
    /* (entered at each phase of a frame: each has a check of its own) */
    static const char *const names[2][3] = {{"pass_copy_color_buffer 0", "pass_copy_color_buffer 1", "pass_copy_color_buffer 2"},
                                            {"pass_copy_color_buffer second 0", "pass_copy_color_buffer second 1", "pass_copy_color_buffer second 2"}};
    const uint32_t *point = (const uint32_t *)((const char *)GP(event) + 0x18);   /* the phase and the kind */
    const int alternate = point[0] < 3 && point[1] < 2 ? spine_alternate_begin(names[point[1]][point[0]]) : 0;
    if (alternate == 1) guest_orig(orig, pass, event);
    else api->spine_color_copy(GP(pass), GP(event));
    if (alternate) spine_alternate_end();
    return 1;
}
PATCH_FUNC(0x802a3700, word(0xd503237f), body(0x045e8f34229b674e), aapcs, none, pass_half_color, orig, guest(0x8353a610, 0x802a6d70, 0x8025dae0),
           sp, as(x0, config), as(x1, holder), as(w2, view_slot), as(w3, kind)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, config, holder, view_slot, kind);
        return;
    }
    api->spine_half_color(GP(config), GP(holder), (uint32_t)view_slot, (uint32_t)kind);
}
PATCH_FUNC(0x802ab6c0, word(0xd503237f), body(0x261cf3f5acec056c), aapcs, x0, pass_draw_main_screen, orig, guest(0x834c0540, 0x835397a0, 0x83539880, 0x834bb8a0, 0x83563500, 0x835632e0, 0x802abb40, 0x8006e970),
           sp, as(x0, screen), as(x1, holder)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, screen, holder);
    static volatile int32_t n;
    count_call(&n, "pass_draw_main_screen");
    const int alternate = spine_alternate_begin("pass_draw_main_screen");
    const uint64_t buffer = alternate == 1 ? guest_orig(orig, screen, holder) : api->spine_main_screen(GP(screen), GP(holder));
    if (alternate) spine_alternate_end();
    return buffer;
}
PATCH_FUNC(0x80285b00, word(0xd503237f), body(0x0b080d6dddd1f3e9), aapcs, none, pass_final_blit, orig, guest(0x8113f120, 0x83539e90, 0x834bb6b0, 0x8007de00),
           sp, as(x0, blit), as(x1, holder), as(x2, window)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, blit, holder, window);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_final_blit");
    const int alternate = spine_alternate_begin("pass_final_blit");
    if (alternate == 1) guest_orig(orig, blit, holder, window);
    else api->spine_window_blit(GP(blit), GP(holder), GP(window));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x807cd380, word(0x7100045f), body(0x5d617c4f7e78cafb), aapcs, none, layer_lists_call, orig, as(x0, holder), as(x1, lists), as(w2, count)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, holder, lists, count);
        return;
    }
    static volatile int32_t n;
    const int checked = spine_check_game("lists", 0, holder, 0, 0);
    if (checked) {
        guest_orig(orig, holder, lists, count);
        spine_check_dry();
    }
    count_call(&n, "layer_lists_call");
    api->spine_layer_lists_call(GP(holder), GP(lists), (int32_t)count);
    if (checked) spine_check_end();
}
PATCH_FUNC(0x8006cd60, word(0xd503237f), body(0xa2d4d563fdbda77b), aapcs, none, layer_list_record_post, orig,
           guest(
               0x8006e970,
               0x8006fc90,
               0x8006ff50,
               0x800700a0,
               0x80078fc0,
               0x8007de00,
               0x80100210,
               0x801060f0,
               0x80270700,
               0x80272ae0,
               0x80273120,
               0x802731c0,
               0x80273630,
               0x802737a0,
               0x802798a0,
               0x8027aa60,
               0x8027c330,
               0x8356dd10,
               0x8027f2b0,
               0x8027f6e0,
               0x8086e790,
               0x808a9970,
               0x8028c510,
               0x80656e30,
               0x80664210,
               0x806668b0,
               0x806688c0,
               0x80668fc0,
               0x8067c9a0,
               0x8067d890,
               0x836144b0,
               0x806dc370,
               0x809ec950,
               0x809ef7f0,
               0x81002bd0,
               0x815020a0,
               0x834bb6b0,
               0x834bd0e0,
               0x834c1e80,
               0x834c2000,
               0x834c2630,
               0x834c47d0,
               0x8351d360,
               0x8351dd30,
               0x8351dda0,
               0x8354c700,
               0x83558ab0,
               0x83562810,
               0x835666b0,
               0x83568010,
               0x835698a0,
               0x835725b0,
               0x83572bb0,
               0x83579320,
               0x835a00b0,
               0x835a2090,
               0x835a5a20,
               0x835b3870,
               0x835b4890,
               0x835bc620,
               0x8360a1b0,
               0x8360b600,
               0x8360c0a0,
               0x8360d180,
               0x8360d380,
               0x8360d430,
               0x8360d6e0,
               0x8360d7b0,
               0x8360d820,
               0x8360d9b0,
               0x8360da30,
               0x8360daf0,
               0x8360dbe0,
               0x8360dcd0,
               0x8360de60,
               0x8360e020,
               0x836143e0,
               0x836189c0,
               0x83618cb0,
               0x83620810,
               0x83621ef0,
               0x83626e70,
               0x836c3670,
               0x836c36f0,
               0x836c4ab0,
               0x80939bd0,
               0x8113f120,
               0x836cd3e0,
               0x836ccd80),
           sp, as(x0, display), as(x1, layer), as(w2, sort_key)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, display, layer, sort_key);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_list_record_post");
    api->spine_layer_list_record_post(GP(display), GP(layer), (int32_t)sort_key);
}
PATCH_FUNC(0x8006e160, word(0xd503237f), body(0xbccec00ed2761b58), aapcs, none, layer_item_step, orig,
           guest(
               0x8006e970,
               0x8006fc90,
               0x8006ff50,
               0x800700a0,
               0x80078fc0,
               0x80100210,
               0x801060f0,
               0x80270700,
               0x80272ae0,
               0x80273120,
               0x802731c0,
               0x80273630,
               0x802737a0,
               0x802798a0,
               0x8027aa60,
               0x8027c330,
               0x8356dd10,
               0x8027f2b0,
               0x8027f6e0,
               0x8086e790,
               0x808a9970,
               0x8028c510,
               0x80656e30,
               0x80664210,
               0x806668b0,
               0x806688c0,
               0x80668fc0,
               0x8067c9a0,
               0x8067d890,
               0x836144b0,
               0x806dc370,
               0x809ec950,
               0x809ef7f0,
               0x81002bd0,
               0x815020a0,
               0x834bd0e0,
               0x834c1e80,
               0x834c2000,
               0x834c2630,
               0x834c47d0,
               0x8351d360,
               0x8351dd30,
               0x8351dda0,
               0x8354c700,
               0x835666b0,
               0x83568010,
               0x835698a0,
               0x835725b0,
               0x83572bb0,
               0x83579320,
               0x835a5a20,
               0x835b3870,
               0x835b4890,
               0x835bc620,
               0x8360a1b0,
               0x8360b600,
               0x8360c0a0,
               0x8360d180,
               0x8360d380,
               0x8360d430,
               0x8360d6e0,
               0x8360d7b0,
               0x8360d820,
               0x8360d9b0,
               0x8360da30,
               0x8360daf0,
               0x8360dbe0,
               0x8360dcd0,
               0x8360de60,
               0x8360e020,
               0x836143e0,
               0x836189c0,
               0x83618cb0,
               0x83620810,
               0x83621ef0,
               0x83626e70,
               0x836c3670,
               0x836c36f0,
               0x836c4ab0,
               0x80939bd0,
               0x8113f120,
               0x836cd3e0,
               0x836ccd80),
           sp, as(x0, layer), as(x1, step)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, layer, step);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_item_step");
    api->spine_layer_item_step(GP(layer), GP(step));
}
PATCH_FUNC(0x8006fe10, word(0xd503237f), body(0x4146cb6577db9a44), aapcs, none, layer_step_kind0, orig,
           guest(0x8006ff50, 0x800700a0, 0x802737a0), sp, as(x0, pipeline), as(x1, step), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pipeline, step, view);
        return;
    }
    api->spine_layer_step_kind0(GP(pipeline), GP(step), (int32_t)view);
}
PATCH_FUNC(0x806dc280, word(0xd503237f), body(0xa3dc6ea34ce749cc), aapcs, none, layer_step_kind1, orig,
           guest(0x806dc370), sp, as(x0, pipeline), as(w1, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pipeline, view);
        return;
    }
    api->spine_layer_step_kind1(GP(pipeline), (int32_t)view);
}
PATCH_FUNC(0x8006f9c0, word(0xd503237f), body(0x57ac9c016461ee5e), aapcs, none, layer_decals_static_shadow, orig,
           guest(0x806668b0, 0x809ec950, 0x806688c0, 0x81002bd0, 0x8006fc90, 0x8086e790, 0x808a9970, 0x835bc620),
           sp, as(x0, pipeline), as(x1, step), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pipeline, step, view);
        return;
    }
    api->spine_layer_decals_static_shadow(GP(pipeline), GP(step), (int32_t)view);
}
PATCH_FUNC(0x80a47660, word(0xd503237f), body(0x9d45b946d1273725), aapcs, none, pass_opaque_xlu, orig,
           guest(
               0x80272ae0,
               0x802731c0,
               0x802737a0,
               0x8028c510,
               0x80656e30,
               0x80664210,
               0x806668b0,
               0x806688c0,
               0x80668fc0,
               0x8067c9a0,
               0x8067d890,
               0x836144b0,
               0x834bd0e0,
               0x834c1e80,
               0x834c2630,
               0x834c47d0,
               0x8351dd30,
               0x8351dda0,
               0x835b3870,
               0x835b4890,
               0x8360a1b0,
               0x8360b600,
               0x8360d180,
               0x8360d380,
               0x8360d430,
               0x8360d6e0,
               0x8360d7b0,
               0x8360d820,
               0x8360d9b0,
               0x8360da30,
               0x8360daf0,
               0x8360dbe0,
               0x8360dcd0,
               0x836189c0,
               0x83618cb0,
               0x83620810,
               0x836c3670,
               0x836c36f0,
               0x80939bd0,
               0x8113f120,
               0x836cd3e0,
               0x836ccd80),
           sp, as(x0, pipeline), as(x1, step), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pipeline, step, view);
        return;
    }
    api->spine_pass_opaque_xlu(GP(pipeline), GP(step), (int32_t)view);
}

PATCH_FUNC(0x80070350, word(0xd503237f), body(0x71488a2964e1c857), aapcs, none, layer_scene_layers, orig,
           guest(
               0x80078fc0,
               0x80100210,
               0x801060f0,
               0x80270700,
               0x80273120,
               0x802731c0,
               0x80273630,
               0x802737a0,
               0x802798a0,
               0x8027aa60,
               0x8027c330,
               0x8356dd10,
               0x8027f2b0,
               0x8027f6e0,
               0x8028c510,
               0x806668b0,
               0x8067d890,
               0x809ef7f0,
               0x815020a0,
               0x834c2000,
               0x8351d360,
               0x8351dd30,
               0x8351dda0,
               0x8354c700,
               0x835666b0,
               0x83568010,
               0x835698a0,
               0x835725b0,
               0x83572bb0,
               0x83579320,
               0x835a5a20,
               0x8360c0a0,
               0x8360de60,
               0x8360e020,
               0x836143e0,
               0x83621ef0,
               0x83626e70,
               0x836273f0,
               0x836c4ab0),
           sp, as(x0, pipeline), as(x1, step), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pipeline, step, view);
        return;
    }
    api->spine_layer_scene_layers(GP(pipeline), GP(step), (int32_t)view);
}
PATCH_FUNC(0x8027e840, word(0xd503237f), body(0x69e0001890e2d608), aapcs, none, layer_post_effects, orig,
           guest(
               0x80078fc0,
               0x80100210,
               0x801060f0,
               0x80270700,
               0x80273120,
               0x802731c0,
               0x80273630,
               0x802737a0,
               0x802798a0,
               0x8027aa60,
               0x8027c330,
               0x8356dd10,
               0x8027f2b0,
               0x8027f6e0,
               0x8028c510,
               0x806668b0,
               0x8067d890,
               0x809ef7f0,
               0x815020a0,
               0x834c2000,
               0x8351d360,
               0x8351dd30,
               0x8351dda0,
               0x8354c700,
               0x835666b0,
               0x83568010,
               0x835698a0,
               0x835725b0,
               0x83572bb0,
               0x83579320,
               0x835a5a20,
               0x8360c0a0,
               0x8360de60,
               0x8360e020,
               0x836143e0,
               0x83621ef0,
               0x83626e70,
               0x836273f0,
               0x836c4ab0),
           sp, as(x0, pipeline), as(x1, step), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pipeline, step, view);
        return;
    }
    api->spine_layer_post_effects(GP(pipeline), GP(step), (int32_t)view);
}
PATCH_FUNC(0x802702e0, word(0xd503237f), body(0xfd3b94d1567dffb6), aapcs, none, layer_step_kind9, orig,
           guest(
               0x80078fc0,
               0x80100210,
               0x801060f0,
               0x80270700,
               0x80273120,
               0x802731c0,
               0x80273630,
               0x802737a0,
               0x802798a0,
               0x8027aa60,
               0x8027c330,
               0x8356dd10,
               0x8027f2b0,
               0x8027f6e0,
               0x8028c510,
               0x806668b0,
               0x8067d890,
               0x809ef7f0,
               0x815020a0,
               0x834c2000,
               0x8351d360,
               0x8351dd30,
               0x8351dda0,
               0x8354c700,
               0x835666b0,
               0x83568010,
               0x835698a0,
               0x835725b0,
               0x83572bb0,
               0x83579320,
               0x835a5a20,
               0x8360c0a0,
               0x8360de60,
               0x8360e020,
               0x836143e0,
               0x83621ef0,
               0x83626e70,
               0x836273f0,
               0x836c4ab0),
           sp, as(x0, pipeline), as(x1, step), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pipeline, step, view);
        return;
    }
    api->spine_layer_step_kind9(GP(pipeline), GP(step), (int32_t)view);
}
/* ---- the node's parts 9, 0xa and 0xf of job_scheduler, in its order, with nothing between them: their bits are taken out of the node's
   word (w23) before the game tests it, and libs runs them where the last one is tested. The game keeps its own state and goes on after it */
enum { NODE_PARTS = 1 << 9 | 1 << 10 | 1 << 15 };
static _Thread_local uint32_t t_parts;
static void note_node(uint32_t word) {   /* (which bits run on which threads: each thread's new bits once) */
    static _Thread_local uint32_t seen;
    if (word & ~seen) {
        seen |= word;
        hos_log("frame spine: job_scheduler: bits %#x run on this thread so far", seen);
    }
}
PATCH_AT(0x80080868, word(0xb94012d7), after, w23, spine_node_begin, w23) {
    note_node(w23);
    t_parts = 0;
    if (!spine()) return w23;
    t_parts = w23 & NODE_PARTS;
    /* (a word with no bits left would skip the node: bit 31, which nothing tests, stands in for the ones taken out) */
    return t_parts ? (w23 & ~(uint32_t)NODE_PARTS) | 1u << 31 : w23;
}
PATCH_AT(0x800809d4, word(0x5280003c), after, none, spine_node_parts, guest(computed), sp) {
    const uint32_t parts = t_parts;
    t_parts = 0;
    if (parts) m_spine->spine_record_frame(parts);
}
/* (the other scheduler: does it run?) */
static void note_other(const char *name) {
    static _Thread_local int n;
    if (n++ < 2) hos_log("frame spine: %s runs on this thread", name);
}
PATCH_AT(0x80083960, word(0xd503237f), before, none, spine_virtual_ran) { note_other("job_scheduler_virtual"); }
/* (a layer job's own run: the game calls it for the third list of layers, part 0xd of the node) */
PATCH_FUNC(0x80083580, word(0xf9400c01), body(0xdc4477d8dfeb6a1a), aapcs, none, spine_layer_job, orig,
           guest(
               0x8006e970,
               0x8006fc90,
               0x8006ff50,
               0x800700a0,
               0x80078fc0,
               0x8007de00,
               0x80100210,
               0x801060f0,
               0x80270700,
               0x80272ae0,
               0x80273120,
               0x802731c0,
               0x80273630,
               0x802737a0,
               0x802798a0,
               0x8027aa60,
               0x8027c330,
               0x8356dd10,
               0x8027f2b0,
               0x8027f6e0,
               0x8086e790,
               0x808a9970,
               0x8028c510,
               0x80656e30,
               0x80664210,
               0x806668b0,
               0x806688c0,
               0x80668fc0,
               0x8067c9a0,
               0x8067d890,
               0x836144b0,
               0x806dc370,
               0x809ec950,
               0x809ef7f0,
               0x81002bd0,
               0x815020a0,
               0x834bb6b0,
               0x834bd0e0,
               0x834c1e80,
               0x834c2000,
               0x834c2630,
               0x834c47d0,
               0x8351d360,
               0x8351dd30,
               0x8351dda0,
               0x8354c700,
               0x83558ab0,
               0x83562810,
               0x835666b0,
               0x83568010,
               0x835698a0,
               0x835725b0,
               0x83572bb0,
               0x83579320,
               0x835a00b0,
               0x835a2090,
               0x835a5a20,
               0x835b3870,
               0x835b4890,
               0x835bc620,
               0x8360a1b0,
               0x8360b600,
               0x8360c0a0,
               0x8360d180,
               0x8360d380,
               0x8360d430,
               0x8360d6e0,
               0x8360d7b0,
               0x8360d820,
               0x8360d9b0,
               0x8360da30,
               0x8360daf0,
               0x8360dbe0,
               0x8360dcd0,
               0x8360de60,
               0x8360e020,
               0x836143e0,
               0x836189c0,
               0x83618cb0,
               0x83620810,
               0x83621ef0,
               0x83626e70,
               0x836c3670,
               0x836c36f0,
               0x836c4ab0,
               0x80939bd0,
               0x8113f120,
               0x836cd3e0,
               0x836ccd80),
           sp, as(x0, job)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, job);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "a layer job the game runs");
    api->spine_layer_job_run(GP(job));
}

/* render_job_record 0x80084de0, from eng_jobs.c's patch of it (1: libs recorded the job; 2: a check began: the game's recorder runs, then spine_check_dry, this again and spine_check_end) */
int spine_render_job(uint64_t queue, uint64_t holder, uint64_t pool, uint64_t key, uint64_t pass, uint64_t range,
                     uint64_t arg) {
    const hr_host_api *api = spine();
    if (!api) return 0;
    static volatile int32_t n;
    if (spine_check_game("render job", queue, holder, pass, 0)) return 2;
    count_call(&n, "render_job_record");
    api->spine_render_job(GP(queue), GP(holder), GP(pool), GP(key), GP(pass), GP(range), GP(arg), spine_check_mode() == SPINE_CHECK_DRY);
    return 1;
}
/* (hr.spine_check=2: the command list pool the game's second recording takes from) */
static void *check_pool(uint64_t pool) {
    void *copy = m_spine->spine_check_pool_make(GP(pool));
    call_host(imp__ZN2nn2os15InitializeMutexEPNS0_9MutexTypeEbi, (uint64_t[]){ARG(copy) + 8, 0, 0}, 3);
    return copy;
}
uint64_t spine_check_pool(uint64_t pool) { return (uint64_t)(uintptr_t)check_pool(pool); }
void spine_check_pool_done(uint64_t copy) { m_spine->spine_check_pool_free(GP(copy)); }
PATCH_FUNC(0x80681320, word(0xd503237f), body(0x986772dbb59ae789), aapcs, none, pass_draw_inline, orig,
           guest(0x801060f0, 0x80100210, 0x802798a0, 0x80078fc0),
           sp, as(x0, queue), as(x1, holder), as(x2, key), as(x3, pass), as(x4, range), as(x5, flags), as(x6, out), as(x7, arg)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, queue, holder, key, pass, range, flags, out, arg);
        return;
    }
    static volatile int32_t n;
    const int checked = spine_check_game("inline pass", queue, holder, pass, out);
    if (checked) {
        guest_orig(orig, queue, holder, key, pass, range, flags, out, arg);
        spine_check_dry();
    }
    count_call(&n, "pass_draw_inline");
    api->spine_pass_inline(GP(queue), GP(holder), GP(key), GP(pass), GP(range), (uint32_t)flags, GP(out), GP(arg));
    if (checked) spine_check_end();
}

PATCH_FUNC(0x8006ec60, word(0xd503237f), body(0x44e5aaf9cc00a861), aapcs, none, layer_pre_draw, orig, guest(0x8006e970, 0x8025b910, 0x835a2090, 0x8093aea0, 0x8005ed00, 0x802737a0), sp,
           as(x0, layer), as(x1, step)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, layer, step);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_pre_draw");
    static volatile int32_t n_make, n_shown, n_dither, n_start, n_capture;
    const uint32_t flags = G32(layer + 0x884);
    if ((flags & 0x204) == 0x204) count_call(&n_make, "layer_pre_draw, pause texture made");
    if (G64(layer + 0x878)) count_call(&n_shown, "layer_pre_draw, pause texture shown or freed");
    if (G64(layer + 0x360)) count_call(&n_dither, "layer_pre_draw, dither");
    if ((flags & 0x10) && G64(layer + 0x228)) count_call(&n_start, "layer_pre_draw, start texture");
    if (G64(layer + 0x208) && (G32(G64(layer + 0x208) + 0x878) & 0xff) == 1) count_call(&n_capture, "layer_pre_draw, capture");
    const int alternate = spine_alternate_begin_for("layer_pre_draw", layer);
    if (alternate == 1) guest_orig(orig, layer, step);
    else api->spine_layer_pre_draw(GP(layer), GP(step));
    if (alternate) spine_alternate_end();
}

PATCH_FUNC(0x806688c0, word(0xd503237f), body(0x1e20a7a1df2bc31a), aapcs, w0, pass_jobs, orig, guest(0x8067c310, 0x801060f0, 0x80100210, 0x802798a0, 0x80078fc0), sp,
           as(x0, view), as(x1, holder), as(w2, pass)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) return (uint32_t)guest_orig(orig, view, holder, pass);
    static volatile int32_t n;
    count_call(&n, "pass_job_caller");
    return api->spine_pass_jobs(GP(view), GP(holder), (uint32_t)pass);
}
PATCH_FUNC(0x8028a2a0, word(0xd503237f), body(0xcc7972a5aa0183c0), aapcs, none, pass_key, orig, guest(0x801060f0, 0x80100210, 0x802798a0, 0x80078fc0), sp,
           as(x0, view), as(x1, holder), as(x2, key)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, view, holder, key);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_key_draw");
    api->spine_pass_key(GP(view), GP(holder), GP(key));
}
PATCH_FUNC(0x8008fc00, word(0x3941880b), body(0x233eb0a0ed714e67), aapcs, w0, draw_material_bind, orig,
           sp, as(x0, context), as(x1, item), as(x30, lr)) {
    const hr_host_api *api = spine();
    if (!api) return (uint32_t)guest_orig(orig, context, item);
    static volatile uint64_t callers[16];   /* (the return addresses seen, once each) */
    for (uint32_t i = 0; i < sizeof callers / sizeof *callers; i++) {
        if (callers[i] == lr) break;
        if (callers[i]) continue;
        callers[i] = lr;
        hos_log("frame spine: draw_material_bind: called by the game too, return to %#llx", (unsigned long long)lr);
        break;
    }
    return api->spine_material_bind(GP(context), GP(item));
}

/* The environment block's write (the first draw of a frame that binds it; 14 functions of the game call it) */
PATCH_FUNC(0x808a3050, word(0xd503237f), body(0x428704bed4686102), aapcs, none, ubo_env_block_write, orig,
           guest(0x8354af60, 0x8354add0),   /* (two of the casts; the body has an indirect call, so the others are covered) */
           sp, as(x0, pass), as(w1, index)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, pass, index);
        return;
    }
    const uint32_t set = index < G32(pass + 0x590) ? index : 0;
    const uint64_t block = G64(pass + 0x598) + 200 * set;   /* (a uniform block: its current copy's data +0x18, its size +0x40) */
    if (!spine_check_memory_game(G64(block + 0x18), G32(block + 0x40))) {
        static volatile int32_t n;
        count_call(&n, "ubo_env_block_write");
        api->spine_env_block_write(GP(pass), (int32_t)index);
        return;
    }
    guest_orig(orig, pass, index);
    spine_check_memory_libs();
    api->spine_env_block_write(GP(pass), (int32_t)index);
    spine_check_memory_end("environment block");
}

/* The choice of the 3D's scale. With hr.spine_check the game's version runs first, then libs' from the same state: the
   result, the object and its samples are compared */
PATCH_FUNC(0x80825aa0, word(0xd503237f), body(0x9d50b626cf21c98a), aapcs, x0, resolution_update, orig, guest(0x83c61d20, 0x83c61d30), sp, as(x0, resolution), as(x1, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) return guest_orig(orig, resolution, frame);
    if (spine_check_control() != 1) return api->spine_resolution_update(GP(resolution), GP(frame));
    enum { OBJECT = 0x1cc, SAMPLES = 2000 * 8 };
    static uint8_t object[2][OBJECT], samples[2][SAMPLES];
    const uint32_t n = G32(resolution + 0x28) * 8u <= SAMPLES ? G32(resolution + 0x28) * 8u : SAMPLES;
    const uint64_t at = G64(resolution + 0x30);
    const int runs = hos_dynres_runs;
    memcpy(object[0], GP(resolution), OBJECT), memcpy(samples[0], GP(at), n);
    const uint64_t game = guest_orig(orig, resolution, frame);
    memcpy(object[1], GP(resolution), OBJECT), memcpy(samples[1], GP(at), n);
    memcpy(GP(resolution), object[0], OBJECT), memcpy(GP(at), samples[0], n);
    hos_dynres_runs = runs;
    const uint64_t libs = api->spine_resolution_update(GP(resolution), GP(frame));
    static int32_t checks, differ;
    static int32_t dynamic;
    dynamic += hos_dynres_runs != runs;
    const int wrong = (game & 0xffffffffffull) != libs || memcmp(object[1], GP(resolution), OBJECT) || memcmp(samples[1], GP(at), n);
    if (wrong && differ++ < 5) {
        hos_log("spine check: resolution: DIFFERS: result game %#llx, libs %#llx; samples %s", (unsigned long long)game, (unsigned long long)libs,
                memcmp(samples[1], GP(at), n) ? "differ" : "equal");
        for (int i = 0, shown = 0; i < OBJECT && shown < 8; i += 4)
            if (memcmp(object[1] + i, GP(resolution + i), 4))
                hos_log("spine check: resolution: +%#x: game %#x, libs %#x", i, *(const uint32_t *)(object[1] + i), G32(resolution + i)), shown++;
    }
    if (++checks % 100 == 1)
        hos_log("spine check: resolution: %d updates (%d of them the game's own choice), %d differ; last %#llx", checks, dynamic, differ, (unsigned long long)libs);
    return libs;
}

/* The sizes the 3D's scale is taken from, and the start of its choice. With hr.spine_check the game's version runs first,
   then libs' from the same state: what they write is compared, the levels in their order */
typedef struct { uint32_t scene[8], control[8], levels[2 * 32]; uint32_t count; } ResolutionBase;
static void resolution_base_read(ResolutionBase *b, uint64_t scene) {
    memset(b, 0, sizeof *b);
    const uint64_t control = G64(scene + 0xb48);
    const uint32_t s[] = {G32(scene + 0xe2c), G32(scene + 0xe50), G32(scene + 0xe54), G32(scene + 0xe58), G32(scene + 0xd84)};
    const uint32_t c[] = {G32(control + 0xc), G32(control + 0x10), G32(control + 0x174), G32(control + 0x178), G32(control + 0x180) & 0xffff,
                          G32(control + 0x1c0), G32(control + 0x1c4), G32(control + 0x1c8)};
    memcpy(b->scene, s, sizeof s), memcpy(b->control, c, sizeof c);
    for (uint64_t n = G64(control + 0x198); n != control + 0x190 && b->count < 32; n = G64(n + 8)) {
        b->levels[2 * b->count] = G32(n - 8), b->levels[2 * b->count + 1] = G32(n - 4);
        b->count++;
    }
    if (b->count != G32(control + 0x1a0)) b->count = 0xff;
}
static void resolution_base_compare(const char *what, const ResolutionBase *game, uint64_t scene) {
    ResolutionBase libs;
    resolution_base_read(&libs, scene);
    float f[3];
    memcpy(f, &libs.scene[1], sizeof f);
    hos_log("spine check: %s: %s; %u levels, against %.0f, base %.0f x %.0f, flags %#x", what, memcmp(game, &libs, sizeof libs) ? "DIFFERS" : "equal",
            libs.count, (double)f[0], (double)f[1], (double)f[2], libs.scene[0]);
    for (size_t i = 0, shown = 0; i < sizeof libs / 4 && shown < 6; i++)
        if (((const uint32_t *)game)[i] != ((const uint32_t *)&libs)[i])
            hos_log("spine check: %s: word %zu: game %#x, libs %#x", what, i, ((const uint32_t *)game)[i], ((const uint32_t *)&libs)[i]), shown++;
}
static void resolution_base_spoil(uint64_t scene, uint32_t flags) {
    const uint64_t control = G64(scene + 0xb48);
    G32(scene + 0xe2c) = flags;
    G32(scene + 0xe50) = G32(scene + 0xe54) = G32(scene + 0xe58) = 0;
    G32(control + 0x10) = 0;
}
PATCH_FUNC(0x80ea2f30, word(0xd503237f), body(0xe701b545072fcbe9), aapcs, none, base_resolution, orig, guest(0x83c61d20, 0x83c61d30), sp, as(x0, scene), as(w1, mode)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, scene, mode);
        return;
    }
    if (spine_check_control() != 1) {
        api->spine_base_resolution(GP(scene), (int32_t)mode);
        return;
    }
    const uint32_t flags = G32(scene + 0xe2c);
    ResolutionBase game;
    resolution_base_spoil(scene, flags);
    guest_orig(orig, scene, mode);
    resolution_base_read(&game, scene);
    resolution_base_spoil(scene, flags);
    api->spine_base_resolution(GP(scene), (int32_t)mode);
    resolution_base_compare("base resolution", &game, scene);
}
PATCH_FUNC(0x831f41d0, word(0xd503237f), body(0xd54971cad313a89f), aapcs, none, resolution_restart, orig, guest(0x83c61d20, 0x83c61d30), sp, as(x0, scene)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, scene);
        return;
    }
    if (spine_check_control() != 1) {
        api->spine_resolution_restart(GP(scene));
        return;
    }
    const uint64_t control = G64(scene + 0xb48);
    const uint32_t flags = G32(scene + 0xe2c);
    ResolutionBase game;
    guest_orig(orig, scene);
    resolution_base_read(&game, scene);
    /* (other values first, so that one that is not written shows) */
    G32(scene + 0xe2c) = flags, G32(scene + 0xd84) = 0x7f800000, G32(control + 0x174) = 1, G32(control + 0x178) = 1;
    *(uint16_t *)GP(control + 0x180) = 0x101;
    api->spine_resolution_restart(GP(scene));
    resolution_base_compare("resolution restart", &game, scene);
}

/* (only what the function writes is put back: there are locks of other threads between the fields)
   The scene's update before its pictures. With hr.spine_check the game's version runs first, then libs' from the same
   state, and all that the two write is compared. Not when something starts over or loads (a second run would do it twice) */
enum { SCENE_REGIONS = 1024, SCENE_BYTES = 0x60000 };
typedef struct { uint64_t at; uint32_t size, offset; const char *name; } SceneRegion;
static SceneRegion s_scene_regions[SCENE_REGIONS];
static int s_scene_region_count, s_scene_full;   /* (full: not all can be put back) */
static uint32_t s_scene_bytes;
static uint8_t s_scene_before[SCENE_BYTES], s_scene_game[SCENE_BYTES];
static void scene_region(const char *name, uint64_t at, uint32_t size) {
    if (!at) return;
    if (s_scene_region_count == SCENE_REGIONS || s_scene_bytes + size > SCENE_BYTES) {
        s_scene_full = 1;
        return;
    }
    s_scene_regions[s_scene_region_count++] = (SceneRegion){at, size, s_scene_bytes, name};
    s_scene_bytes += (size + 7) & ~7u;
}
static void scene_regions(uint64_t scene) {
    s_scene_region_count = s_scene_full = 0, s_scene_bytes = 0;
    const uint64_t list = G64(G64(ARG(IMG_PTR(0x84c9e880))));
    const uint64_t slots = G64(list + 0x58), pipeline = G64(slots), control = G64(scene + 0xb48), grid = G64(scene + 0xaf8);
    scene_region("scene", scene, 0xcf8);   /* (a lock is next) */
    scene_region("scene's second part", scene + 0xd18, 0x1600 - 0xd18);
    /* (a frame's last word but one is an unused gap in which the game leaves stack bytes; the object holds three frames) */
    static const uint32_t choice[][2] = {{0, 0xa4}, {0xa8, 0x108}, {0x10c, 0x16c}, {0x170, 0x1cc}};
    for (size_t i = 0; i < sizeof choice / sizeof *choice; i++) scene_region("choice", control + choice[i][0], choice[i][1] - choice[i][0]);
    scene_region("samples", G64(control + 0x30), G32(control + 0x28) * 8 <= 16000 ? G32(control + 0x28) * 8 : 16000);
    scene_region("pipeline time", pipeline + 0x3b3c, 4);
    scene_region("pipeline flags", pipeline + 0x3b14, 4);
    if (G64(pipeline + 0x30f0)) scene_region("probe texture a", G64(pipeline + 0x30f0) + 0x1168, 8), scene_region("probe texture b", G64(pipeline + 0x30f0) + 0x1218, 8);
    for (uint32_t i = 0; i < G32(scene + 0x988) && i < 4; i++) {
        scene_region("item", G64(scene + 0x990) + 0x8d0 * i, 0x18);
        const uint64_t holder = G64(G64(scene + 0x990) + 0x8d0 * i);
        if (holder) {
            scene_region("holder's camera", holder + 0x78, 16), scene_region("holder's flags", holder + 0x90, 4);
            scene_region("holder's color", holder + 0x9c, 16), scene_region("holder's last flags", holder + 0x8e8, 4);
        }
    }
    for (uint32_t i = 0; i < G32(scene + 0x998) && i < 4; i++) scene_region("second item", G64(scene + 0x9a0) + 0x648 * i, 0x18);
    scene_region("grid's lists", grid + 0x40, 0x38);
    scene_region("grid's count", grid + 0x120, 4);
    scene_region("grid's others", G64(grid + 0x60), G32(grid + 0x5c) * 8);
    scene_region("grid's main", G64(grid + 0x70), G32(grid + 0x6c) * 8);
    for (uint64_t n = G64(grid + 0x48); n != grid + 0x40; n = G64(n + 8)) scene_region("grid's node", n, 16);
    scene_region("focus", G64(scene + 0xb78), 0x28);
    scene_region("focus views", G64(G64(scene + 0xb78) + 0x10), G32(G64(scene + 0xb78) + 8) * 0x28);
    scene_region("depth of field", G64(G64(scene + 0xb38) + 0x10), G32(G64(scene + 0xb38) + 8) * 0x2e0);
    scene_region("sun shadow", G64(scene + 0xb30) + 0x24, 4);
    scene_region("sun shadow's view", G64(G64(scene + 0xb30) + 0x18), 0x10);
    scene_region("probe copy", G64(scene + 0xbf0), 0x50);
    scene_region("fog", G64(scene + 0xc50) + 0x18, 8);
    scene_region("local shadow flags", G64(scene + 0xba8) + 0xc0c, 4);
    const uint64_t config = G64(pipeline + 0x1b70);
    for (uint32_t i = 0; i < G32(config + 8) && i < 4; i++) scene_region("view scale", G64(config + 0x10) + 0x53d8 * i + 0x5328, 8);
    scene_region("picture settings", G64(G64(ARG(IMG_PTR(0x84ca9c20)))) + 8, 2);
    scene_region("anti-aliasing", G64(G64(ARG(IMG_PTR(0x84ca9c20)))) + 0xb0, 1);
    scene_region("bake state", G64(scene + 0xc70) + 0x28, 4);
}
static void scene_copy_out(uint8_t *to) { for (int i = 0; i < s_scene_region_count; i++) memcpy(to + s_scene_regions[i].offset, GP(s_scene_regions[i].at), s_scene_regions[i].size); }
static void scene_copy_in(const uint8_t *from) { for (int i = 0; i < s_scene_region_count; i++) memcpy(GP(s_scene_regions[i].at), from + s_scene_regions[i].offset, s_scene_regions[i].size); }
extern volatile uint64_t hos_res_module;   /* (runtime/nn_vi.c logs the 3D's scale from it) */
PATCH_FUNC(0x831f3200, word(0x39788008), body(0x8276292566fdd672), aapcs, none, scene_update, orig, guest(0x83c61d20, 0x83c61d30), sp, as(x0, scene), as(w1, paused)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, scene, paused);
        return;
    }
    hos_res_module = scene;
    static int32_t compared, plain, differ;
    const int quiet = spine_check_control() != 1 || !(G32(scene + 0xe20) & 2) || (G32(scene + 0xe40) & 0xffffff) || G32(G64(scene + 0xc70) + 0x28) == 1 || G32(G64(scene + 0xc70) + 0x28) == 3 || (G32(scene + 0xe20) & 0x40) || (G64(scene + 0xe20) & (1u << 10));
    if (quiet) {
        api->spine_scene_update(GP(scene), paused);
        plain++;
        return;
    }
    const int runs = hos_dynres_runs;
    scene_regions(scene);
    if (s_scene_full) {
        api->spine_scene_update(GP(scene), paused);
        plain++;
        return;
    }
    scene_copy_out(s_scene_before);
    guest_orig(orig, scene, paused);
    scene_copy_out(s_scene_game);
    scene_copy_in(s_scene_before);
    hos_dynres_runs = runs;
    api->spine_scene_update(GP(scene), paused);
    int bad = 0;
    for (int i = 0; i < s_scene_region_count; i++) {
        const SceneRegion *r = &s_scene_regions[i];
        if (!memcmp(s_scene_game + r->offset, GP(r->at), r->size)) continue;
        bad = 1;
        if (differ < 8)
            for (uint32_t k = 0, shown = 0; k + 4 <= r->size && shown < 4; k += 4)
                if (*(uint32_t *)(s_scene_game + r->offset + k) != G32(r->at + k))
                    hos_log("spine check: scene update: %s +%#x: game %#x, libs %#x", r->name, k, *(uint32_t *)(s_scene_game + r->offset + k), G32(r->at + k)), shown++;
    }
    differ += bad;
    if (++compared % 100 == 1) hos_log("spine check: scene update: %d compared, %d differ, %d not compared; %d regions, %u bytes", compared, differ, plain, s_scene_region_count, s_scene_bytes);
}

/* The display's size and mode. With hr.spine_check the game's version runs first, then libs' from the same state: what they
   write in the settings, the target, the display and the window is compared. The listeners are called by both */
static void display_regions(uint64_t settings, uint64_t target) {
    s_scene_region_count = s_scene_full = 0, s_scene_bytes = 0;
    scene_region("settings", settings + 8, 0x550 - 8);
    scene_region("settings' last byte", settings + 0x5a4, 1);
    const uint64_t display = G64(G64(G64(G64(ARG(IMG_PTR(0x84ca6bc0)))) + 0x18));
    scene_region("output's flags", display + 0x590, 5), scene_region("output's size", display + 0x780, 8), scene_region("output's changes", display + 0x7d0, 4);
    scene_region("window's crop", G64(G64(G64(ARG(IMG_PTR(0x84cacc98)))) + 0x80) + 0xab, 0x11);
    if (target) scene_region("target", target + 0x233, 0x15);
}
GUEST_FN_PTR(p_display_cast, x0, as(x0, uint64_t, object), as(x1, uint64_t, type));
PATCH_FUNC(0x806702e0, word(0xd503237f), body(0xa9089638bcebe7ee), aapcs, none, display_update, orig, guest(0x83c61d20, 0x83c61d30), sp, as(x0, settings), as(x1, target)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, settings, target);
        return;
    }
    if (spine_check_control() != 1) {
        api->spine_display_update(GP(settings), GP(target));
        return;
    }
    static int32_t compared, differ, changed;
    const int refresh = oot_frame_refresh(0);
    const uint32_t frame = G32(settings + 0x10) ^ G32(settings + 0x14) << 16;
    const uint64_t type = G64(ARG(IMG_PTR(0x84cb4810)));
    const uint64_t owner = G64(type) ? p_display_cast(CODE(*(void **)GP(G64(target))), target, type) : 0;
    display_regions(settings, owner);
    scene_copy_out(s_scene_before);
    guest_orig(orig, settings, target);
    scene_copy_out(s_scene_game);
    scene_copy_in(s_scene_before);
    if (refresh) oot_frame_refresh(1);
    api->spine_display_update(GP(settings), GP(target));
    int bad = 0;
    for (int i = 0; i < s_scene_region_count; i++) {
        const SceneRegion *r = &s_scene_regions[i];
        for (uint32_t k = 0; k < r->size; k++)
            if (s_scene_game[r->offset + k] != *(uint8_t *)GP(r->at + k)) {
                if (differ < 8) hos_log("spine check: display: %s +%#x: game %#x, libs %#x", r->name, k, s_scene_game[r->offset + k], *(uint8_t *)GP(r->at + k));
                bad = 1;
                break;
            }
    }
    differ += bad;
    const int is_changed = refresh || frame != (G32(settings + 0x10) ^ G32(settings + 0x14) << 16);
    changed += is_changed;
    if (++compared % 100 == 1 || is_changed)
        hos_log("spine check: display: %d compared, %d differ, %d with a new frame size or a refresh; frame %u x %u, mode %u, profile %u, target %s", compared, differ, changed, G32(settings + 0x10),
                G32(settings + 0x14), *(uint8_t *)GP(settings + 0x54a), *(uint8_t *)GP(settings + 0x547), owner ? "compared" : "not compared");
}

/* The sun shadow's quality object (its sizes: our setting). With hr.spine_check the game's version runs first and all that the
   two write in the object and in its views is compared */
PATCH_FUNC(0x80ea2450, word(0xd503237f), body(0x31f0ddf245d011d4), aapcs, none, sun_shadow_quality_init, orig, guest(0x8005ea70), sp, as(x0, quality), as(x1, context),
           as(x2, heap)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, quality, context, heap);
        return;
    }
    if (!spine_check_control()) {
        api->spine_sun_shadow_quality_init(GP(quality), GP(context), GP(heap));
    } else {
        uint8_t before[0x108], game[0x108], libs[0x108];
        memcpy(before, GP(quality), sizeof before);
        /* (outside the object: the module's flags, and a byte and a word of the first view's shadow. Set to other values
           before each of the two, so that one that is not written shows) */
        uint16_t *flags = (uint16_t *)GP(context + 0xd14);
        uint8_t *shadow = (uint8_t *)GP(G64(context + 0xd60));
        const uint16_t old_flags = *flags;
        uint32_t outside[2][3];
        *flags = old_flags & (uint16_t)~0x2002, shadow[0x4c8] = 1, *(uint32_t *)(shadow + 0x2b0) = 0;
        guest_orig(orig, quality, context, heap);
        outside[0][0] = *flags, outside[0][1] = shadow[0x4c8], outside[0][2] = *(uint32_t *)(shadow + 0x2b0);
        memcpy(game, GP(quality), sizeof game);
        memcpy(GP(quality), before, sizeof before);
        *flags = old_flags & (uint16_t)~0x2002, shadow[0x4c8] = 1, *(uint32_t *)(shadow + 0x2b0) = 0;
        api->spine_sun_shadow_quality_init(GP(quality), GP(context), GP(heap));
        memcpy(libs, GP(quality), sizeof libs);
        outside[1][0] = *flags, outside[1][1] = shadow[0x4c8], outside[1][2] = *(uint32_t *)(shadow + 0x2b0);
        hos_log("spine check: sun shadow quality, outside its object: game %#x %u %u, libs %#x %u %u: %s", outside[0][0], outside[0][1], outside[0][2],
                outside[1][0], outside[1][1], outside[1][2], memcmp(outside[0], outside[1], sizeof outside[0]) ? "DIFFER" : "equal");
        uint64_t a, b;
        memcpy(&a, game + 0x18, 8), memcpy(&b, libs + 0x18, 8);
        const uint32_t views = *(const uint32_t *)(game + 0x10);
        const int views_differ = !a || !b || memcmp(GP(a), GP(b), views * 16ull) != 0;
        memcpy(game + 0x18, libs + 0x18, 8);   /* (each its own array) */
        int differ = 0;
        for (int i = 0; i < 0x108; i += 4)
            if (memcmp(game + i, libs + i, 4) && differ++ < 8)
                hos_log("spine check: sun shadow quality +%#x: libs %#x, game %#x", i, *(const uint32_t *)(libs + i), *(const uint32_t *)(game + i));
        hos_log("spine check: sun shadow quality: %d words of 66 differ, %u views %s", differ, views, views_differ ? "DIFFER" : "equal");
    }
    const uint16_t *s = (const uint16_t *)GP(quality + 0x78);
    hos_log("frame spine: sun shadow sizes by libs: %u %u %u %u %u %u %u %u %u", s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7], s[8]);
}

/* The sun shadow's pass, with hr.spine_check only (libs' step calls it here then, else its own): one frame the game's, the
   next one libs' */
/* ---- the view's depths (libs agl_DepthBufferDraw, gsys_DepthPasses). Inside a checked game pass the game's own run */
PATCH_FUNC(0x8067a5f0, word(0xd503237f), body(0x054c5dce71c147cc), aapcs, none, pass_nld_levels, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, config), as(x1, holder), as(w2, view_slot)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, config, holder, view_slot);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_nld_levels");
    const int alternate = spine_alternate_begin("pass_nld_levels");
    if (alternate == 1) guest_orig(orig, config, holder, view_slot);
    else api->spine_linear_depths(GP(config), GP(holder), (uint32_t)view_slot);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8067a850, word(0xd503237f), body(0x91bfd9281322366e), aapcs, none, pass_nld_level, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, config), as(x1, holder), as(w2, view_slot), as(w3, mask), as(w4, second), as(w5, quarter), as(w6, from_linear)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, config, holder, view_slot, mask, second, quarter, from_linear);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_nld_level");
    api->spine_reduced_depth(GP(config), GP(holder), (uint32_t)view_slot, (uint32_t)mask, (uint32_t)second, (uint32_t)quarter, (uint32_t)from_linear);
}
PATCH_FUNC(0x8067aa20, word(0xd503237f), body(0x441b60b3abcba1de), aapcs, none, pass_raw_depth_chain, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, buffer), as(x1, holder), as(w2, level), as(w3, option)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, buffer, holder, level, option);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_raw_depth_chain");
    api->spine_depth_allocate_raw(GP(buffer), GP(holder), (uint32_t)level, (uint32_t)option);
}
PATCH_FUNC(0x80679b70, word(0xd503237f), body(0x97095ff04c8d515c), aapcs, none, pass_nld_chain, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, buffer), as(x1, holder), as(w2, level)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, buffer, holder, level);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_nld_chain");
    api->spine_depth_allocate_linear(GP(buffer), GP(holder), (uint32_t)level);
}
PATCH_FUNC(0x80038030, word(0xd503237f), body(0x6b86c6bdbb695355), aapcs, none, depth_level_draw, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, buffer), as(x1, holder), as(w2, level), as(w3, flags)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, buffer, holder, level, flags);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "depth_level_draw");
    api->spine_depth_draw(GP(buffer), GP(holder), (uint32_t)level, (uint32_t)flags);
}
PATCH_FUNC(0x8067acb0, word(0xd503237f), body(0xf7f93aa7788abbe8), aapcs, none, depth_buffer_set_depth, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, buffer), as(w1, level), as(w2, kind), as(x3, texture)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, buffer, level, kind, texture);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "depth_buffer_set_depth");
    api->spine_depth_set_texture(GP(buffer), (uint32_t)level, (uint32_t)kind, GP(texture));
}
PATCH_FUNC(0x8067d890, word(0xb9400808), body(0x22437f53ab517ffd), aapcs, none, depth_grid_gather, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, buffer), as(x1, holder)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME || !api->spine_depth_gather_is_translated(GP(buffer))) {
        guest_orig(orig, buffer, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_occlusion_grid_gather");
    const int alternate = spine_alternate_begin("pass_occlusion_grid_gather");
    if (alternate == 1) guest_orig(orig, buffer, holder);
    else api->spine_depth_gather_grid(GP(buffer), GP(holder));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80660190, word(0xb9400808), body(0x0d6628293f631d43), aapcs, none, pass_sun_occlusion_clear, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, occlusion), as(x1, holder)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, occlusion, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_sun_occlusion_clear");
    const int alternate = spine_alternate_begin("pass_sun_occlusion_clear");
    if (alternate == 1) guest_orig(orig, occlusion, holder);
    else api->spine_sun_occlusion_clear(GP(occlusion), GP(holder));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80668fc0, word(0xd503237f), body(0xc40b67e4c2a10381), aapcs, none, spine_sun_shadow_pass, orig,
           guest(0x80667d20, 0x806688c0, 0x8351dd30, 0x8351dda0), sp, as(x0, shadow), as(x1, holder), as(x2, view)) {
    const hr_host_api *api = spine();
    const int alternate = api ? spine_alternate_begin("sun shadow pass") : 0;
    if (alternate == 2) {
        api->spine_sun_shadow_pass(GP(shadow), GP(holder), GP(view));
    } else {
        guest_orig(orig, shadow, holder, view);
    }
    if (alternate) spine_alternate_end();
}
/* ---- the see-through models' depth, the light clusters */
PATCH_FUNC(0x80680b80, word(0xd503237f), body(0x4abf964b8683bf9a), aapcs, none, pass_xlu_zprepass, orig, guest(0x801060f0, 0x80100210, 0x802798a0, 0x80078fc0),
           sp, as(x0, groups), as(x1, holder), as(x2, view), as(w3, item_mask), as(w4, quiet), as(x5, arg), as(w6, camera)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, groups, holder, view, item_mask, quiet, arg, camera);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_xlu_zprepass");
    const int alternate = spine_alternate_begin("pass_xlu_zprepass");
    if (alternate == 1) guest_orig(orig, groups, holder, view, item_mask, quiet, arg, camera);
    else api->spine_xlu_zprepass(GP(groups), GP(holder), GP(view), (uint32_t)item_mask, (uint32_t)quiet, GP(arg), (uint32_t)camera);
    if (alternate) spine_alternate_end();
}
/* ---- the G-buffer's merge (pass_linear_depth_grid's, pass_pre_deferred_depth's) */
PATCH_FUNC(0x8067cfc0, word(0xb94aa808), body(0x99a435071b3aaf68), aapcs, none, gbuffer_merge, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, format), as(x1, holder)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, format, holder);
        return;
    }
    static volatile int32_t n, none;
    if (G32(format + 0xaa8)) count_call(&n, "gbuffer_merge");
    else count_call(&none, "gbuffer_merge (no channels)");
    const int alternate = spine_alternate_begin("gbuffer_merge");
    if (alternate == 1) guest_orig(orig, format, holder);
    else api->spine_gbuffer_merge(GP(format), GP(holder));
    if (alternate) spine_alternate_end();
}
/* ---- the view's targets cleared */
PATCH_FUNC(0x8067fe20, word(0xf9429048), body(0x83b967ed49aa3f08), aapcs, none, scene_clear, orig, guest(0x8353a610, 0x8351dda0, 0x836144b0),
           sp, as(x0, deferred), as(x1, holder), as(x2, view), as(x3, debug)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, deferred, holder, view, debug);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_compute_12x1");
    const int alternate = spine_alternate_begin("pass_compute_12x1");
    if (alternate == 1) guest_orig(orig, deferred, holder, view, debug);
    else api->spine_scene_clear(GP(G64(deferred + 0x18)), GP(holder), GP(view), debug ? GP(debug) : NULL);
    if (alternate) spine_alternate_end();
}
/* (its depth grid's constants: 0x390 bytes of the view block's current copy) */
PATCH_FUNC(0x80680730, word(0xd503237f), body(0x4da6e0b0c6676458), aapcs, none, depth_grid_constants, orig, as(x0, buffer)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, buffer);
        return;
    }
    if (!spine_check_memory_game(G64(buffer + 0x2ab0), 0x348)) {
        api->spine_depth_write_constants(GP(buffer));
        return;
    }
    guest_orig(orig, buffer);
    spine_check_memory_libs();
    G32(buffer + 0x18) -= 1;   /* (its frame count) */
    api->spine_depth_write_constants(GP(buffer));
    spine_check_memory_end("depth grid constants");
}
/* ---- the view's depth prepared, and its copy for the soft edges */
PATCH_FUNC(0x806790d0, word(0xd503237f), body(0x19bf7ac94c1b080b), aapcs, none, scene_depth_prepare, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, config), as(x1, holder), as(w2, view), as(w3, options), as(x4, frustum)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, config, holder, view, options, frustum);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_scene_depth_helper");
    const int alternate = spine_alternate_begin("pass_scene_depth_helper");
    if (alternate == 1) guest_orig(orig, config, holder, view, options, frustum);
    else api->spine_scene_depth_prepare(GP(config), GP(holder), (uint32_t)view, (uint32_t)options, GP(frustum));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80666d20, word(0xd503237f), body(0x148312692fdd8f66), aapcs, none, soft_edge_depth, orig, guest(0x806668b0, 0x8353a610, 0x8351dda0),
           sp, as(x0, config), as(x1, holder), as(w2, view), as(w3, in_list), as(w4, moves_format)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, config, holder, view, in_list, moves_format);
        return;
    }
    static volatile int32_t n[2];
    count_call(&n[in_list & 1], (in_list & 1) ? "pass_soft_edge_depth (in the list)" : "pass_soft_edge_depth (beside)");
    const int alternate = spine_alternate_begin("pass_soft_edge_depth");
    if (alternate == 1) guest_orig(orig, config, holder, view, in_list, moves_format);
    else api->spine_soft_edge_depth(GP(config), GP(holder), (uint32_t)view, (uint32_t)in_list, (uint32_t)moves_format);
    if (alternate) spine_alternate_end();
}
/* ---- the foliage's dispatches, the occlusion depth and the camera alpha (called by pass_vegetation_compute) */
PATCH_FUNC(0x80290f20, word(0xd503237f), body(0x71f159742d1a9ae6), aapcs, none, foliage_culling, orig, guest(0x80587b30, 0x82c235c0), sp, as(x0, context), as(x1, holder), as(x2, view)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, context, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "foliage_culling");
    const int alternate = spine_alternate_begin("foliage_culling");
    if (alternate == 1) guest_orig(orig, context, holder, view);
    else api->spine_foliage_culling(GP(context), GP(holder), GP(view));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x808832f0, word(0xb9403008), body(0xe98219578a41dfb1), aapcs, none, foliage_mesh_placement, orig, sp, as(x0, system), as(x1, holder), as(x2, view)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, system, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "foliage_mesh_placement");
    const int alternate = spine_alternate_begin("foliage_mesh_placement");
    if (alternate == 1) guest_orig(orig, system, holder, view);
    else api->spine_foliage_mesh_placement(GP(system), GP(holder), GP(view));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80583d90, word(0xb9403008), body(0x0a85f2cac27b8aed), aapcs, none, foliage_shadow_impostors, orig, sp, as(x0, system), as(x1, holder), as(x2, view)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, system, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "foliage_shadow_impostors");
    const int alternate = spine_alternate_begin("foliage_shadow_impostors");
    if (alternate == 1) guest_orig(orig, system, holder, view);
    else api->spine_foliage_shadow_impostors(GP(system), GP(holder), GP(view));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x802ad740, word(0xd503237f), body(0x70de81a06fd26b47), aapcs, none, occlusion_depth, orig, guest(0x8353a610, 0x8351dda0), sp, as(x0, buffer), as(x1, holder), as(x2, callback), as(x3, view)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, buffer, holder, callback, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "occlusion_depth");
    const int alternate = spine_alternate_begin("occlusion_depth");
    if (alternate == 1) guest_orig(orig, buffer, holder, callback, view);
    else api->spine_occlusion_depth(GP(buffer), GP(holder), GP(callback), GP(view));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80291fc0, word(0xd503237f), body(0x0b0c99b4ddf7d97d), aapcs, none, camera_alpha, orig, guest(0x8353a610, 0x8351dda0), sp, as(x0, renderer), as(x1, holder), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, renderer, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "camera_alpha");
    const int alternate = spine_alternate_begin("camera_alpha");
    if (alternate == 1) guest_orig(orig, renderer, holder, view);
    else api->spine_camera_alpha(GP(renderer), GP(holder), (uint32_t)view);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x80684b20, word(0xd503237f), body(0xe971bc6e88170660), aapcs, w0, occlusion_queries, orig, sp, as(x0, set), as(x1, holder), as(w2, view), as(w3, report)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) return guest_orig(orig, set, holder, view, report);
    static volatile int32_t n;
    count_call(&n, "occlusion_queries");
    const int alternate = spine_alternate_begin("occlusion_queries");
    const uint64_t drawn = alternate == 1 ? guest_orig(orig, set, holder, view, report)
                                          : api->spine_occlusion_queries(GP(set), GP(holder), (uint32_t)view, (uint32_t)report);
    if (alternate) spine_alternate_end();
    return drawn;
}
/* the pipeline's listener (gsys::PipelineListener). No check of its own: what the hooks draw is checked inside */
#define PIPELINE_HOOK(name, hook) \
    const hr_host_api *api = spine(); \
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) { \
        guest_orig(orig, self, holder, point, pipeline, view); \
        return; \
    } \
    static volatile int32_t n; \
    count_call(&n, name); \
    api->spine_pipeline_hook(GP(self), hook, GP(holder), (int32_t)point, GP(pipeline), GP(view));
PATCH_FUNC(0x80076640, word(0x3941c008), body(0x280e33c99be1e59b), aapcs, none, hook_prepare, orig, guest(0x83c62460, 0x83c62470), sp, as(x0, self), as(x1, holder), as(w2, point), as(x3, pipeline), as(x4, view)) {
    PIPELINE_HOOK("pipeline hook prepare", 0)
}
PATCH_FUNC(0x80076cd0, word(0x3941c008), body(0xe5d71e2a6eb95b51), aapcs, none, hook_draw, orig, guest(0x83c62460, 0x83c62470), sp, as(x0, self), as(x1, holder), as(w2, point), as(x3, pipeline), as(x4, view)) {
    PIPELINE_HOOK("pipeline hook draw", 1)
}
PATCH_FUNC(0x80076c10, word(0x3941c008), body(0x05f079fa87834470), aapcs, none, hook_scene_layers, orig, guest(0x83c62460, 0x83c62470), sp, as(x0, self), as(x1, holder), as(w2, point), as(x3, pipeline), as(x4, view)) {
    PIPELINE_HOOK("pipeline hook scene_layers", 2)
}
PATCH_FUNC(0x80076580, word(0x3941c008), body(0xd47a53e3c46409d4), aapcs, none, hook_effects, orig, guest(0x83c62460, 0x83c62470), sp, as(x0, self), as(x1, holder), as(w2, point), as(x3, pipeline), as(x4, view)) {
    PIPELINE_HOOK("pipeline hook effects", 3)
}
PATCH_FUNC(0x80077ae0, word(0x3941c008), body(0x72e53f0b935d9c50), aapcs, none, hook_last, orig, guest(0x83c62460, 0x83c62470), sp, as(x0, self), as(x1, holder), as(w2, point), as(x3, pipeline), as(x4, view)) {
    PIPELINE_HOOK("pipeline hook last", 4)
}
#undef PIPELINE_HOOK
PATCH_FUNC(0x802910a0, word(0xb9401c28), body(0xdfda3398699c4a3c), aapcs, x0, vegetation_compute, orig, guest(0x80290cc0, 0x80291850, 0x80291950, 0x80291c60, 0x8353a610, 0x80587b30, 0x806668b0, 0x82c235c0, 0x8351dda0), sp, as(x0, pass), as(x1, event)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) return guest_orig(orig, pass, event);
    static const char *const names[] = {"pass_vegetation_compute 0", "pass_vegetation_compute 1", "pass_vegetation_compute (another)"};
    const int32_t phase = *(const int32_t *)GP(event + 0x18), kind = *(const int32_t *)GP(event + 0x1c);   /* (gsys::ColorCopyEvent's) */
    const int which = kind || phase < 0 || phase > 1 ? 2 : phase;
    static volatile int32_t n[3];
    count_call(&n[which], names[which]);
    const int alternate = spine_alternate_begin(names[which]);
    uint64_t result = 1;
    if (alternate == 1) result = guest_orig(orig, pass, event);
    else api->spine_vegetation_compute(GP(pass), GP(event));
    if (alternate) spine_alternate_end();
    return result;
}
PATCH_FUNC(0x802a1ab0, word(0xb94bc008), body(0x5da1ecb1b3b1321d), aapcs, none, sky_tables, orig, guest(0x8353a610), sp, as(x0, sky), as(x1, holder), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, sky, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "sky_tables");
    const int alternate = spine_alternate_begin("sky_tables");
    if (alternate == 1) guest_orig(orig, sky, holder, view);
    else api->spine_sky_tables(GP(sky), GP(holder), (uint32_t)view);
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x802ab030, word(0x39406008), body(0xd7d83d5d72468350), aapcs, none, sampled_view, orig, guest(0x8353a610), sp, as(x0, views), as(x1, holder), as(w2, view), as(x3, texture)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, views, holder, view, texture);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "sampled_view");
    const int alternate = spine_alternate_begin("sampled_view");
    if (alternate == 1) guest_orig(orig, views, holder, view, texture);
    else api->spine_sampled_view(GP(views), GP(holder), (uint32_t)view, GP(texture));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x8361ef90, word(0x39470008), body(0xa5e0643d8b8499ae), aapcs, none, decal_ao, orig, guest(0x8353a610, 0x8351dda0), sp, as(x0, decals), as(x1, holder)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, decals, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "decal_ao");
    const int alternate = spine_alternate_begin("decal_ao");
    if (alternate == 1) guest_orig(orig, decals, holder);
    else api->spine_decal_ao(GP(decals), GP(holder));
    if (alternate) spine_alternate_end();
}
/* ---- the last frame's textures moved, and the shading rates' image */
PATCH_FUNC(0x8065c660, word(0xd503237f), body(0xcb14820f5972187e), aapcs, none, reprojection_draw, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, views), as(x1, holder), as(w2, view), as(x3, depth)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, views, holder, view, depth);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_depth_buffer");
    const int alternate = spine_alternate_begin("pass_depth_buffer");
    if (alternate == 1) guest_orig(orig, views, holder, view, depth);
    else api->spine_reprojection(GP(views), GP(holder), (uint32_t)view, GP(depth));
    if (alternate) spine_alternate_end();
}
PATCH_FUNC(0x802a81e0, word(0xd503237f), body(0x8616e5acd2e255ce), aapcs, none, shading_rate_image_draw, orig, guest(0x8353a610, 0x8351dda0),
           sp, as(x0, part), as(x1, holder), as(w2, slot), as(x3, view), as(x4, config), as(x5, texture_b), as(x6, texture_d), as(w7, has_surface)) {
    const hr_host_api *api = spine();
    if (!api || spine_check_mode() == SPINE_CHECK_GAME) {
        guest_orig(orig, part, holder, slot, view, config, texture_b, texture_d, has_surface);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "shading_rate_draw");
    const int alternate = spine_alternate_begin("shading_rate_draw");
    if (alternate == 1) guest_orig(orig, part, holder, slot, view, config, texture_b, texture_d, has_surface);
    else api->spine_shading_rate_image(GP(part), GP(holder), GP(view), GP(config), GP(texture_b), GP(texture_d), (uint32_t)has_surface);
    if (alternate) spine_alternate_end();
}
