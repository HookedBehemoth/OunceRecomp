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
void imp__ZN2nn2os13FinalizeMutexEPNS0_9MutexTypeE(Ctx *c);
void imp__ZN2nn2os11UnlockMutexEPNS0_9MutexTypeE(Ctx *c);
void imp__ZN2nn2os9WaitEventEPNS0_9EventTypeE(Ctx *c);
void imp__ZN2nn2os11SignalEventEPNS0_9EventTypeE(Ctx *c);
void imp__ZN2nn2os15WaitSystemEventEPNS0_15SystemEventTypeE(Ctx *c);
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
static void grass_cut_owner_tell(void *owner) { grass_cut_owner_event(owner); }
GUEST_FN(0x8125af80, none, vfx_emitter_construct, as(x0, void *, emitter), as(x1, const void *, owner));
GUEST_FN(0x8025b910, x0, sead_persp_proj_inline_a, as(x0, void *, projection));
static const void *projection_matrix(void *projection) { return (const void *)(uintptr_t)sead_persp_proj_inline_a(projection); }
GUEST_FN(0x836144b0, x0, debug_clear_color_bytes, as(x0, void *, debug));
static const uint8_t *debug_clear_color(void *debug) { return (const uint8_t *)GP(debug_clear_color_bytes(debug)); }
GUEST_FN(0x802eacc0, none, sead_method_tree_call, as(x0, void *, node));
GUEST_FN(0x83539990, none, gfx_immediate_wait, as(x0, void *, list));
GUEST_FN(0x8005ebe0, x0, heap_alloc_ptr, as(x0, uint64_t, size), as(x1, void *, heap), as(w2, int32_t, align));
static void *heap_alloc(uint64_t size, void *heap, int32_t align) { return (void *)(uintptr_t)heap_alloc_ptr(size, heap, align); }


/* ---- the game's virtual functions (code: the pointer from the object's table, a host function) */
GUEST_FN(0x800a8df0, x0, gfx_buffer_map, as(x0, uint64_t, buffer));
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
int oot_frame_refresh(int set);
uint32_t hr_host_display_refresh_wanted(void *settings) { return oot_display_refresh(ARG(settings)); }
uint64_t hr_host_window_frame_size(void) { return oot_window_frame_size(); }
float hr_host_sun_shadow_scale(void) { return oot_sun_shadow_scale(); }
static void delegate_invoke(void *code, const void *delegate, const void *argument) { p_delegate_invoke(CODE(code), delegate, argument); }
/* (while libs' version is compared, the game's has updated the object already) */
/* (while libs' version is compared, the game's has told the listener already) */

/* ---- the operating system, and the renderer */
static void lock_mutex(void *m) { call_host(imp__ZN2nn2os9LockMutexEPNS0_9MutexTypeE, (uint64_t[]){ARG(m)}, 1); }
uint32_t hr_host_try_lock_mutex(void *m) {
    return (uint32_t)call_host(imp__ZN2nn2os12TryLockMutexEPNS0_9MutexTypeE, (uint64_t[]){ARG(m)}, 1) & 1;
}
static void unlock_mutex(void *m) { call_host(imp__ZN2nn2os11UnlockMutexEPNS0_9MutexTypeE, (uint64_t[]){ARG(m)}, 1); }
/* (the SDK's waits for a value: the game's threads wait with the same) */
GUEST_FN(0x85786980, x0, std_libcpp_atomic_monitor, as(x0, const void *, value));
GUEST_FN(0x857869d0, none, std_libcpp_atomic_wait, as(x0, const void *, value), as(x1, uint64_t, monitor));
GUEST_FN(0x85786920, none, std_cxx_atomic_notify_all, as(x0, const void *, value));
uint64_t hr_host_atomic_monitor(const void *value) { return std_libcpp_atomic_monitor(value); }
void hr_host_atomic_wait(const void *value, uint64_t monitor) { std_libcpp_atomic_wait(value, monitor); }
void hr_host_atomic_notify_all(const void *value) { std_cxx_atomic_notify_all(value); }
void hr_host_yield_thread(void) { call_host(imp__ZN2nn2os11YieldThreadEv, NULL, 0); }
void *hr_host_thread_value(uint32_t slot) {
    const uint64_t v = hos_tls_value(slot);
    return v ? GP(v) : NULL;
}
uint32_t hos_frame_whole_of(uint64_t at, float amount);   /* frame_counters.c */
uint32_t hr_host_whole_frames(const void *counter, float frames) { return hos_frame_whole_of(ARG(counter), frames); }
uint64_t hr_host_system_tick(void) { return hos_ticks(); }
static uint32_t worker_index(void) {   /* (the engine's: its TLS slot's value - 1, else the core) */
    const uint64_t v = hos_tls_value(g_worker_tls_slot);
    return v ? (uint32_t)(v - 1) : (uint32_t)hos_current_core(0);
}
void hos_oot_save_picture_viewport(int32_t *x, int32_t *y, uint32_t *width, uint32_t *height);   /* oot_probes.c */
void hr_host_adjust_viewport(int32_t *x, int32_t *y, uint32_t *width, uint32_t *height) { hos_oot_save_picture_viewport(x, y, width, height); }
const hr_host_api *frame_spine_any(void);
/* The transient textures. Who places and parks them is fixed for the whole run:
   - hr.spine on: libs (agl_DynamicTexturePlaces.h), also for the game's code, whose calls the patches of dta_alloc and
     dta_free (frame_spine_draw.c) lead to libs' allocator, also inside a checked function's game version;
   - hr.spine off: rt_slots.c, through target_patch (patches.h). With libs' none of its functions does anything. */
void imp__ZN2nn2os28IsMutexLockedByCurrentThreadEPKNS0_9MutexTypeE(Ctx *c);   /* nn_os_sync.c */
uint64_t nvn_virtual_pool_tail(void);                                         /* nvn_native.c */
uint32_t hr_host_is_mutex_held(void *m) {
    return call_host(imp__ZN2nn2os28IsMutexLockedByCurrentThreadEPKNS0_9MutexTypeE, (uint64_t[]){ARG(m)}, 1) != 0;
}
uint32_t hr_host_park_frames(void) {
    const int v = (int)setting_int(SET_RT_PARK_FRAMES);
    return v > 0 ? (uint32_t)v : 1;
}
uint32_t hr_host_park_fill(void) {
    const int v = (int)setting_int(SET_RT_PARK_FILL);
    return v > 0 ? (uint32_t)v : 100;
}
/* (twice the game's pool, whose textures share memory where the slots do not, and at least 512 MB; nothing else lies in the
   pool's tail) */
uint64_t hr_host_transient_range_size(uint64_t pool_size) {
    const uint64_t setting = (uint64_t)setting_int(SET_RT_SLOTS_MB) << 20, least = 512ull << 20, tail = nvn_virtual_pool_tail();
    const uint64_t size = setting ? setting : pool_size * 2 > least ? pool_size * 2 : least;
    return size < tail ? size : tail;
}
uint64_t hr_host_virtual_pool_range(const void *pool, uint64_t *size) {
    const nvn_pool *p = pool;
    if (p->magic != NVN_MAGIC('P', 'O', 'O', 'L') || p->mem) return 0;
    *size = p->size;
    return p->gpu;
}
uint32_t hr_host_transient_pool(uint64_t begin, uint64_t end) {
    const int made = rx_direct()->transient_pool(begin, end);
    hos_log("transient textures: libs places them at %#llx..%#llx%s", (unsigned long long)begin, (unsigned long long)end,
            made ? "" : ": the back end made no pool, they stay in the game's");
    return made != 0;
}
uint64_t hr_host_transient_image_need(uint32_t target, uint32_t format, uint32_t samples, uint32_t width, uint32_t height, uint32_t depth,
                                     uint32_t levels, uint64_t *alignment) {
    nvn_texdesc d = {0};
    d.target = (int)target, d.format = (int)format, d.samples = samples ? (int)samples : 1;
    d.width = width, d.height = height, d.depth = depth, d.levels = levels;
    return rx_direct()->image_need(&d, alignment);
}
void hr_host_transient_slot(uint64_t address, uint64_t size) { rx_direct()->transient_slot(address, size); }
void hr_host_transient_outside(const char *name, uint32_t width, uint32_t height, uint64_t size) {
    char w[160];
    snprintf(w, sizeof w, "%.60s %ux%u, %llu KB", name ? name : "?", width, height, (unsigned long long)(size >> 10));
    rx_direct()->host_event("a transient target placed outside the slots", w);
}
void hr_host_target_given(const void *texture, uint64_t address) {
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
void *hr_host_dta_alloc_at(uint32_t place, void *dta, void *holder, const void *desc, uint32_t flags) {
    uint64_t named[7];   /* (the descriptor: its first word is the name) */
    memcpy(named, desc, sizeof named);
    named[0] = hos_img_addr(s_texture_places[place].name);   /* (the image is relocated; the return address is not) */
    return GP(dta_alloc_libs(frame_spine_any(), s_texture_places[place].lr, ARG(dta), ARG(holder), ARG(named), flags));
}
uint32_t hr_host_local_shadow_rounding(void) { return (uint32_t)setting_int(SET_RT_QUANT); }
float hr_host_local_shadow_scale(void) { return oot_local_shadow_scale(); }
void hr_host_name_layer_list(void) { gpu_name_next_list(GPU_LIST_LAYER, 0); }
void passes_inline_note(uint64_t key, uint64_t drawctx, int is_view_pass);   /* passes.c */
void hr_host_inline_pass_note(const void *key, void *holder, uint32_t is_view_pass) { passes_inline_note(ARG(key), ARG(holder), (int)is_view_pass); }
void ndsr_network_run_by_hand(uint64_t net, uint64_t cmd, uint64_t block);   /* ndsr.c's row in the game's function */
void hr_host_upscale(void *network, void *commands, const void *arguments) { ndsr_network_run_by_hand(ARG(network), ARG(commands), ARG(arguments)); }
void hr_host_name_compute_list(void) { gpu_name_next_list(GPU_LIST_COMPUTE, 0); }
void hr_host_name_gate_list(void) { gpu_name_next_list(GPU_LIST_GATE, 0); }
void hr_host_name_head_list(void) { gpu_name_next_list(GPU_LIST_HEAD, 0); }
static void count_call(volatile int32_t *n, const char *what) {
    const int32_t k = os_atomic_inc(n);
    if (k % 100 == 1) hos_log("frame spine: %s: %d calls by libs", what, k);
}
void hr_host_count_step(int32_t step) {
    static volatile int32_t n[10];
    static const char *const names[10] = {"step 0", "step 1", "step 2", "step 3", "step 4", "step 5", "step 6", "step 7", "step 8", "step 9"};
    if (step >= 0 && step < 10) count_call(&n[step], names[step]);
}
void hr_host_name_job_list(const void *record) {   /* (list_kinds.c's and eng_jobs.c's rows in the game's function) */
    gpu_name_next_list(GPU_LIST_JOB, 0);
    eng_jobs_set_view(CODE(record));
}
static void fatal(const char *message) { hos_fatal(NULL, "frame spine: %s", message); }

#define CALL_FIELD(result, name, parameters) result(*name) parameters;
struct spine_calls { ENGINE_FUNCTION_LIST(CALL_FIELD) ENGINE_VIRTUAL_LIST(CALL_FIELD) ENGINE_SYSTEM_LIST(CALL_FIELD) };
#define CALL_ENTRY(result, name, parameters) .name = name,
/* (the same, for the module: hr_host.h HR_HOST_EXE_IMPORTS) */
void hr_host_lock_mutex(void *m) { lock_mutex(m); }
void hr_host_unlock_mutex(void *m) { unlock_mutex(m); }
void hr_host_initialize_mutex(void *m, uint32_t recursive, int32_t lock_level) {
    Ctx c;
    memset(&c, 0, sizeof c);
    c.x[0] = ARG(m);
    c.x[1] = recursive;
    c.x[2] = (uint32_t)lock_level;
    imp__ZN2nn2os15InitializeMutexEPNS0_9MutexTypeEbi(&c);
}
void hr_host_finalize_mutex(void *m) {
    Ctx c;
    memset(&c, 0, sizeof c);
    c.x[0] = ARG(m);
    imp__ZN2nn2os13FinalizeMutexEPNS0_9MutexTypeE(&c);
}
void hr_host_wait_event(void *e) {
    Ctx c;
    memset(&c, 0, sizeof c);
    c.x[0] = ARG(e);
    imp__ZN2nn2os9WaitEventEPNS0_9EventTypeE(&c);
}
void hr_host_signal_event(void *e) {
    Ctx c;
    memset(&c, 0, sizeof c);
    c.x[0] = ARG(e);
    imp__ZN2nn2os11SignalEventEPNS0_9EventTypeE(&c);
}
void hr_host_wait_system_event(void *e) {
    Ctx c;
    memset(&c, 0, sizeof c);
    c.x[0] = ARG(e);
    imp__ZN2nn2os15WaitSystemEventEPNS0_15SystemEventTypeE(&c);
}
void hr_host_fatal(const char *message) { fatal(message); }
uint32_t hr_host_worker_index(void) { return worker_index(); }
static const spine_calls s_calls = {ENGINE_FUNCTION_LIST(CALL_ENTRY) ENGINE_VIRTUAL_LIST(CALL_ENTRY) ENGINE_SYSTEM_LIST(CALL_ENTRY)};

#define ADDRESS_FIELD(name) void *name;
struct spine_addresses { ENGINE_ADDRESS_LIST(ADDRESS_FIELD) ENGINE_OBJECT_LIST(ADDRESS_FIELD) void *image_begin, *image_end, *shadow_bias, *debug_shape_draw, *vfx_bind_function, *scene_prepare, *scene_before_water, *scene_phase, *scene_end, *scene_color_copy, *static_shadow_bias, *pCascadeJobCall, *pObserverNothing, *pVfxNothingA, *pVfxNothingB, *pDirectCameraUpdate, *pNotBoundA, *pNotBoundB, *pNotBoundC, *pStubShapeCount, *pStubBlendDraw, *pStubNothingA, *pStubNothingB, *pStubNothingC, *pStubNothingD; };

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
    static os_once once;
    os_once_run(&once, spine_start, NULL);
    return m_spine;
}
const hr_host_api *frame_spine(void) { return spine(); }
const hr_host_api *frame_spine_any(void) { return spine(); }
const hr_host_api *frame_spine_started(void) { return m_spine; }   /* (without starting it) */

/* (the functions the patches below may run through the calls; each game body has an indirect call, so any other is covered) */
PATCH_FUNC(0x807ccda0, word(0xd503237f), body(0x9e10d0677784fcca), aapcs, none, layer_lists_call_caller, orig,
           as(x0, display), as(x1, holder), as(w2, sorts)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, display, holder, sorts);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_lists_call_caller");
    api->spine_layer_lists_sort_and_call(GP(display), GP(holder), (uint32_t)sorts);
}
PATCH_FUNC(0x802aba50, word(0x39540408), body(0x871bd514276c3178), aapcs, none, layer_lists_caller, orig,
           as(x0, renderer), as(x1, holder), as(w2, display)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, renderer, holder, display);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_lists_caller");
    api->spine_layer_lists_caller(GP(renderer), GP(holder), (uint32_t)display);
}
PATCH_FUNC(0x802711b0, word(0xd503237f), body(0xe208644bfd807afe), aapcs, none, ndsr_layer_draw, orig,
           as(x0, layer), as(x1, holder), as(x2, target)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, layer, holder, target);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ndsr_layer_draw");
    api->spine_smaa_layer(GP(layer), GP(holder), GP(target));
}
PATCH_FUNC(0x81291e00, word(0xd503237f), body(0xa41a370c7a199691), aapcs, w0, vfx_particle_draw, orig, as(x0, renderer), as(x1, command), as(x2, info)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, renderer, command, info);
    static volatile int32_t n;
    count_call(&n, "vfx_particle_draw");
    return api->spine_vfx_particle_draw(GP(renderer), GP(command), GP(info));
}
PATCH_FUNC(0x805e5a30, word(0xb940a848), body(0x15669928f27c9d15), aapcs, w0, vfx_renderer_setup, orig, as(x0, command), as(x1, renderer), as(x2, info)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, command, renderer, info);
    static volatile int32_t n;
    count_call(&n, "vfx_renderer_setup");
    return api->spine_vfx_renderer_setup(GP(renderer), GP(command), GP(info));
}
/* (libs' own draws bind without it: for the game's callers) */
PATCH_FUNC(0x80101ec0, word(0xd503237f), body(0xdc8f8fc8c6320e7d), aapcs, none, sysbind_system, orig, as(x0, camera)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, camera);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "sysbind_system");
    api->spine_vfx_system_bind(GP(camera));
}
PATCH_FUNC(0x802650f0, word(0x39406008), body(0x93afb9986c068097), aapcs, none, pass_ui_layer_b, orig, as(x0, step)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, step);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_ui_layer_b");
    api->spine_layer_target_begin(GP(step));
}
PATCH_FUNC(0x802abe30, word(0x3941b408), body(0xf34211161d4277bf), aapcs, none, pass_copy_aa, orig,
           as(x0, pass), as(x1, holder), as(x2, input)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pass, holder, input);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_copy_aa");
    api->spine_tone_mapping(GP(pass), GP(holder), GP(input));
}
PATCH_FUNC(0x802a7380, word(0x39406008), body(0x37a1c636e3b6e267), aapcs, none, pass_scene_source_draw, orig,
           as(x0, source), as(x1, holder), as(w2, view_slot), as(x3, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, source, holder, view_slot, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "f_802a7380");
    api->spine_scene_source_draw(GP(source), GP(holder), (uint32_t)view_slot, GP(view));
}
PATCH_FUNC(0x802a54e0, word(0x39406008), body(0xa24fcf6ba2b76e6a), aapcs, none, pass_fog_type3, orig, as(x0, source), as(x1, holder), as(w2, view_slot), as(x3, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, source, holder, view_slot, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_fog_type3");
    api->spine_fog_reduced(GP(source), GP(holder), (uint32_t)view_slot, GP(view));
}
PATCH_FUNC(0x8065fa70, word(0xb9400808), body(0x9d75198ce01abbd9), aapcs, none, pass_scene_dispatch, orig,
           as(x0, pass), as(x1, holder), as(x2, config)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, pass, holder, config);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_scene_dispatch");
    api->spine_scene_dispatch(GP(pass), GP(holder), GP(config));
}
PATCH_FUNC(0x8027c330, word(0xd503237f), body(0x93aac19729585dd9), aapcs, none, vfx_scene_method, orig, as(x0, view), as(x1, holder), as(x2, views), as(w3, method), as(w4, variation), as(x5, unk5), as(x6, context), as(w7, kind)) {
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
PATCH_FUNC(0x80664210, word(0xd503237f), body(0x27917edbc2e52edd), aapcs, none, vfx_compute_unrecorded, orig, as(x0, vfx), as(x1, holder), as(x2, view), as(x3, config),
           as(w4, point)) {
    guest_orig(orig, vfx, holder, view, config, point);
}
PATCH_FUNC(0x81260fc0, word(0xbd40dc00), body(0xad40b66bb332ce26), aapcs, none, vfx_compute_2x1, orig, as(x0, emitter),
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
extern uint32_t determinism_eset_seed(uint64_t eset, uint64_t res, uint32_t drawn);
PATCH_FUNC(0x8126f440, word(0xd503237f), body(0x3aa31e13389830ea), aapcs, w0, vfx_set_create, orig, as(x0, set), as(x1, owner), as(w2, number), as(x3, info)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, set, owner, number, info);
    const uint32_t libs = (uint32_t)api->spine_vfx_set_create(GP(set), GP(owner), number, GP(info)) & 1;
    if (libs) G32(set + 0x3b4) = determinism_eset_seed(set, owner, G32(set + 0x3b4));
    return libs;
}
PATCH_FUNC(0x8126f660, word(0xd503237f), body(0x4cd196115e77c5f1), aapcs, w0, vfx_set_init, orig, as(x0, set), as(x1, info)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, set, info);
    return (uint32_t)api->spine_vfx_set_init(GP(set), GP(info));
}
/* (the emitters that start later) */
PATCH_FUNC(0x8126ff40, word(0xb9401c08), body(0x21596c1dffdd6914), aapcs, none, vfx_set_init_pending, orig, as(x0, set), as(x1, info)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, set, info);
        return;
    }
    api->spine_vfx_set_init_pending(GP(set), GP(info));
}
/* (a set's copies to the GPU's buffers in a frame; on the calculation's threads) */
PATCH_FUNC(0x81270c20, word(0x39406008), body(0x71939235155fbdc4), aapcs, none, vfx_set_write, orig, as(x0, set), as(w1, copy), as(x2, info)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, set, copy, info);
        return;
    }
    api->spine_vfx_set_write(GP(set), copy, GP(info));
}
PATCH_FUNC(0x809edb50, word(0xd503237f), body(0x7196ec962997c078), aapcs, none, pass_copy_target, orig,
           as(x0, from), as(x1, holder), as(x2, to)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, from, holder, to);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_copy_target");
    api->spine_copy_texture(GP(from), GP(holder), GP(to));
}
PATCH_FUNC(0x80279e10, word(0xd503237f), body(0xb0c0e39b27e118d2), aapcs, w0, scene_listener_draw, orig,
           as(x0, scene), as(x1, event)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, scene, event);
    static volatile int32_t n;
    count_call(&n, "scene_listener_draw");
    api->spine_cube_face(GP(scene), GP(event));
    return 1;
}
PATCH_FUNC(0x80663980, word(0x395c0008), body(0x59792c4d23d29662), aapcs, none, pass_stars, orig, as(x0, stars), as(x1, holder), as(x2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, stars, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_stars");
    api->spine_stars(GP(stars), GP(holder), GP(view));
}
PATCH_FUNC(0x802ab6c0, word(0xd503237f), body(0x261cf3f5acec056c), aapcs, x0, pass_draw_main_screen, orig,
           as(x0, screen), as(x1, holder)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, screen, holder);
    static volatile int32_t n;
    count_call(&n, "pass_draw_main_screen");
    const uint64_t buffer = api->spine_main_screen(GP(screen), GP(holder));
    return buffer;
}
PATCH_FUNC(0x80285b00, word(0xd503237f), body(0x0b080d6dddd1f3e9), aapcs, none, pass_final_blit, orig,
           as(x0, blit), as(x1, holder), as(x2, window)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, blit, holder, window);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_final_blit");
    api->spine_window_blit(GP(blit), GP(holder), GP(window));
}
PATCH_FUNC(0x807cd380, word(0x7100045f), body(0x5d617c4f7e78cafb), aapcs, none, layer_lists_call, orig, as(x0, holder), as(x1, lists), as(w2, count)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, holder, lists, count);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_lists_call");
    api->spine_layer_lists_call(GP(holder), GP(lists), (int32_t)count);
}
PATCH_FUNC(0x8006cd60, word(0xd503237f), body(0xa2d4d563fdbda77b), aapcs, none, layer_list_record_post, orig,
           as(x0, display), as(x1, layer), as(w2, sort_key)) {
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
           as(x0, layer), as(x1, step)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, layer, step);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "layer_item_step");
    api->spine_layer_item_step(GP(layer), GP(step));
}
/* the 3D layer's draw, and the function object that calls it (the compiler copied the draw into it). The steps they lead to
   have no other callers (guest(): the functions the steps run) */
PATCH_FUNC(0x83613900, word(0x79510808), body(0xf1d3b1bd9353bd4d), aapcs, none, layer_3d_draw_method, orig,
           as(x0, layer), as(x1, step)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, layer, step);
        return;
    }
    api->spine_layer_3d_draw(GP(layer), GP(step));
}
PATCH_FUNC(0x8006f8b0, word(0xf9400408), body(0x93a1039b97e33923), aapcs, none, layer_3d_delegate_invoke, orig,
           as(x0, delegate), as(x1, step)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, delegate, step);
        return;
    }
    api->spine_layer_item_invoke(GP(delegate), GP(step));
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
PATCH_AT(0x800809d4, word(0x5280003c), after, none, spine_node_parts, guest(computed)) {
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
           as(x0, job)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, job);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "a layer job the game runs");
    api->spine_layer_job_run(GP(job));
}

/* render_job_record 0x80084de0, from eng_jobs.c's patch of it (1: libs recorded the job) */
int spine_render_job(uint64_t queue, uint64_t holder, uint64_t pool, uint64_t key, uint64_t pass, uint64_t range,
                     uint64_t arg) {
    const hr_host_api *api = spine();
    if (!api) return 0;
    static volatile int32_t n;
    count_call(&n, "render_job_record");
    api->spine_render_job(GP(queue), GP(holder), GP(pool), GP(key), GP(pass), GP(range), GP(arg));
    return 1;
}
PATCH_FUNC(0x80681320, word(0xd503237f), body(0x986772dbb59ae789), aapcs, none, pass_draw_inline, orig,
           as(x0, queue), as(x1, holder), as(x2, key), as(x3, pass), as(x4, range), as(x5, flags), as(x6, out), as(x7, arg)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, queue, holder, key, pass, range, flags, out, arg);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_draw_inline");
    api->spine_pass_inline(GP(queue), GP(holder), GP(key), GP(pass), GP(range), (uint32_t)flags, GP(out), GP(arg));
}

PATCH_FUNC(0x806688c0, word(0xd503237f), body(0x1e20a7a1df2bc31a), aapcs, w0, pass_jobs, orig,
           as(x0, view), as(x1, holder), as(w2, pass)) {
    const hr_host_api *api = spine();
    if (!api) return (uint32_t)guest_orig(orig, view, holder, pass);
    static volatile int32_t n;
    count_call(&n, "pass_job_caller");
    return api->spine_pass_jobs(GP(view), GP(holder), (uint32_t)pass);
}
PATCH_FUNC(0x8028a2a0, word(0xd503237f), body(0xcc7972a5aa0183c0), aapcs, none, pass_key, orig,
           as(x0, view), as(x1, holder), as(x2, key)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, view, holder, key);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_key_draw");
    api->spine_pass_key(GP(view), GP(holder), GP(key));
}
PATCH_FUNC(0x8008fc00, word(0x3941880b), body(0x233eb0a0ed714e67), aapcs, w0, draw_material_bind, orig,
           as(x0, context), as(x1, item), as(x30, lr)) {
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
           /* (two of the casts; the body has an indirect call, so the others are covered) */
           sp, as(x0, pass), as(w1, index)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, pass, index);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "ubo_env_block_write");
    api->spine_env_block_write(GP(pass), (int32_t)index);
}

PATCH_FUNC(0x80825aa0, word(0xd503237f), body(0x9d50b626cf21c98a), aapcs, x0, resolution_update, orig, as(x0, resolution), as(x1, frame)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) return guest_orig(orig, resolution, frame);
    return api->spine_resolution_update(GP(resolution), GP(frame));
}

PATCH_FUNC(0x80ea2f30, word(0xd503237f), body(0xe701b545072fcbe9), aapcs, none, base_resolution, orig, as(x0, scene), as(w1, mode)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, scene, mode);
        return;
    }
    api->spine_base_resolution(GP(scene), (int32_t)mode);
}
PATCH_FUNC(0x831f41d0, word(0xd503237f), body(0xd54971cad313a89f), aapcs, none, resolution_restart, orig, as(x0, scene)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, scene);
        return;
    }
    api->spine_resolution_restart(GP(scene));
}

extern volatile uint64_t hos_res_module;   /* (runtime/nn_vi.c logs the 3D's scale from it) */
PATCH_FUNC(0x831f3200, word(0x39788008), body(0x8276292566fdd672), aapcs, none, scene_update, orig, as(x0, scene), as(w1, paused)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, scene, paused);
        return;
    }
    hos_res_module = scene;
    api->spine_scene_update(GP(scene), paused);
}

PATCH_FUNC(0x806702e0, word(0xd503237f), body(0xa9089638bcebe7ee), aapcs, none, display_update, orig, as(x0, settings), as(x1, target)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, settings, target);
        return;
    }
    api->spine_display_update(GP(settings), GP(target));
}

PATCH_FUNC(0x80ea2450, word(0xd503237f), body(0x31f0ddf245d011d4), aapcs, none, sun_shadow_quality_init, orig, as(x0, quality), as(x1, context),
           as(x2, heap)) {
    const hr_host_api *api = frame_spine_any();
    if (!api) {
        guest_orig(orig, quality, context, heap);
        return;
    }
    api->spine_sun_shadow_quality_init(GP(quality), GP(context), GP(heap));
    const uint16_t *s = (const uint16_t *)GP(quality + 0x78);
    hos_log("frame spine: sun shadow sizes by libs: %u %u %u %u %u %u %u %u %u", s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7], s[8]);
}

/* ---- the view's depths (libs agl_DepthBufferDraw, gsys_DepthPasses) */
PATCH_FUNC(0x8067a5f0, word(0xd503237f), body(0x054c5dce71c147cc), aapcs, none, pass_nld_levels, orig,
           as(x0, config), as(x1, holder), as(w2, view_slot)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, config, holder, view_slot);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_nld_levels");
    api->spine_linear_depths(GP(config), GP(holder), (uint32_t)view_slot);
}
PATCH_FUNC(0x8067a850, word(0xd503237f), body(0x91bfd9281322366e), aapcs, none, pass_nld_level, orig,
           as(x0, config), as(x1, holder), as(w2, view_slot), as(w3, mask), as(w4, second), as(w5, quarter), as(w6, from_linear)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, config, holder, view_slot, mask, second, quarter, from_linear);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_nld_level");
    api->spine_reduced_depth(GP(config), GP(holder), (uint32_t)view_slot, (uint32_t)mask, (uint32_t)second, (uint32_t)quarter, (uint32_t)from_linear);
}
PATCH_FUNC(0x8067aa20, word(0xd503237f), body(0x441b60b3abcba1de), aapcs, none, pass_raw_depth_chain, orig,
           as(x0, buffer), as(x1, holder), as(w2, level), as(w3, option)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, buffer, holder, level, option);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_raw_depth_chain");
    api->spine_depth_allocate_raw(GP(buffer), GP(holder), (uint32_t)level, (uint32_t)option);
}
PATCH_FUNC(0x80679b70, word(0xd503237f), body(0x97095ff04c8d515c), aapcs, none, pass_nld_chain, orig,
           as(x0, buffer), as(x1, holder), as(w2, level)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, buffer, holder, level);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_nld_chain");
    api->spine_depth_allocate_linear(GP(buffer), GP(holder), (uint32_t)level);
}
PATCH_FUNC(0x80038030, word(0xd503237f), body(0x6b86c6bdbb695355), aapcs, none, depth_level_draw, orig,
           as(x0, buffer), as(x1, holder), as(w2, level), as(w3, flags)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, buffer, holder, level, flags);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "depth_level_draw");
    api->spine_depth_draw(GP(buffer), GP(holder), (uint32_t)level, (uint32_t)flags);
}
PATCH_FUNC(0x80660190, word(0xb9400808), body(0x0d6628293f631d43), aapcs, none, pass_sun_occlusion_clear, orig,
           as(x0, occlusion), as(x1, holder)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, occlusion, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_sun_occlusion_clear");
    api->spine_sun_occlusion_clear(GP(occlusion), GP(holder));
}
PATCH_FUNC(0x80668fc0, word(0xd503237f), body(0xc40b67e4c2a10381), aapcs, none, spine_sun_shadow_pass, orig,
           as(x0, shadow), as(x1, holder), as(x2, view)) {
    guest_orig(orig, shadow, holder, view);
}
/* ---- the see-through models' depth, the light clusters */
PATCH_FUNC(0x80680b80, word(0xd503237f), body(0x4abf964b8683bf9a), aapcs, none, pass_xlu_zprepass, orig,
           as(x0, groups), as(x1, holder), as(x2, view), as(w3, item_mask), as(w4, quiet), as(x5, arg), as(w6, camera)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, groups, holder, view, item_mask, quiet, arg, camera);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_xlu_zprepass");
    api->spine_xlu_zprepass(GP(groups), GP(holder), GP(view), (uint32_t)item_mask, (uint32_t)quiet, GP(arg), (uint32_t)camera);
}
/* ---- the view's targets cleared */
PATCH_FUNC(0x8067fe20, word(0xf9429048), body(0x83b967ed49aa3f08), aapcs, none, scene_clear, orig,
           as(x0, deferred), as(x1, holder), as(x2, view), as(x3, debug)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, deferred, holder, view, debug);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_compute_12x1");
    api->spine_scene_clear(GP(G64(deferred + 0x18)), GP(holder), GP(view), debug ? GP(debug) : NULL);
}
/* (its depth grid's constants: 0x390 bytes of the view block's current copy) */
PATCH_FUNC(0x80680730, word(0xd503237f), body(0x4da6e0b0c6676458), aapcs, none, depth_grid_constants, orig, as(x0, buffer)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, buffer);
        return;
    }
    api->spine_depth_write_constants(GP(buffer));
}
/* ---- the view's depth prepared, and its copy for the soft edges */
PATCH_FUNC(0x806790d0, word(0xd503237f), body(0x19bf7ac94c1b080b), aapcs, none, scene_depth_prepare, orig,
           as(x0, config), as(x1, holder), as(w2, view), as(w3, options), as(x4, frustum)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, config, holder, view, options, frustum);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_scene_depth_helper");
    api->spine_scene_depth_prepare(GP(config), GP(holder), (uint32_t)view, (uint32_t)options, GP(frustum));
}
/* ---- the foliage's dispatches, the occlusion depth and the camera alpha (called by pass_vegetation_compute) */
PATCH_FUNC(0x80290f20, word(0xd503237f), body(0x71f159742d1a9ae6), aapcs, none, foliage_culling, orig, as(x0, context), as(x1, holder), as(x2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, context, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "foliage_culling");
    api->spine_foliage_culling(GP(context), GP(holder), GP(view));
}
PATCH_FUNC(0x808832f0, word(0xb9403008), body(0xe98219578a41dfb1), aapcs, none, foliage_mesh_placement, orig, as(x0, system), as(x1, holder), as(x2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, system, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "foliage_mesh_placement");
    api->spine_foliage_mesh_placement(GP(system), GP(holder), GP(view));
}
PATCH_FUNC(0x80583d90, word(0xb9403008), body(0x0a85f2cac27b8aed), aapcs, none, foliage_shadow_impostors, orig, as(x0, system), as(x1, holder), as(x2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, system, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "foliage_shadow_impostors");
    api->spine_foliage_shadow_impostors(GP(system), GP(holder), GP(view));
}
PATCH_FUNC(0x802ad740, word(0xd503237f), body(0x70de81a06fd26b47), aapcs, none, occlusion_depth, orig, as(x0, buffer), as(x1, holder), as(x2, callback), as(x3, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, buffer, holder, callback, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "occlusion_depth");
    api->spine_occlusion_depth(GP(buffer), GP(holder), GP(callback), GP(view));
}
PATCH_FUNC(0x80291fc0, word(0xd503237f), body(0x0b0c99b4ddf7d97d), aapcs, none, camera_alpha, orig, as(x0, renderer), as(x1, holder), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, renderer, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "camera_alpha");
    api->spine_camera_alpha(GP(renderer), GP(holder), (uint32_t)view);
}
PATCH_FUNC(0x80684b20, word(0xd503237f), body(0xe971bc6e88170660), aapcs, w0, occlusion_queries, orig, as(x0, set), as(x1, holder), as(w2, view), as(w3, report)) {
    const hr_host_api *api = spine();
    if (!api) return guest_orig(orig, set, holder, view, report);
    static volatile int32_t n;
    count_call(&n, "occlusion_queries");
    const uint64_t drawn = api->spine_occlusion_queries(GP(set), GP(holder), (uint32_t)view, (uint32_t)report);
    return drawn;
}
PATCH_FUNC(0x802a1ab0, word(0xb94bc008), body(0x5da1ecb1b3b1321d), aapcs, none, sky_tables, orig, as(x0, sky), as(x1, holder), as(w2, view)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, sky, holder, view);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "sky_tables");
    api->spine_sky_tables(GP(sky), GP(holder), (uint32_t)view);
}
PATCH_FUNC(0x802ab030, word(0x39406008), body(0xd7d83d5d72468350), aapcs, none, sampled_view, orig, as(x0, views), as(x1, holder), as(w2, view), as(x3, texture)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, views, holder, view, texture);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "sampled_view");
    api->spine_sampled_view(GP(views), GP(holder), (uint32_t)view, GP(texture));
}
PATCH_FUNC(0x8361ef90, word(0x39470008), body(0xa5e0643d8b8499ae), aapcs, none, decal_ao, orig, as(x0, decals), as(x1, holder)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, decals, holder);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "decal_ao");
    api->spine_decal_ao(GP(decals), GP(holder));
}
/* ---- the last frame's textures moved, and the shading rates' image */
PATCH_FUNC(0x8065c660, word(0xd503237f), body(0xcb14820f5972187e), aapcs, none, reprojection_draw, orig,
           as(x0, views), as(x1, holder), as(w2, view), as(x3, depth)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, views, holder, view, depth);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "pass_depth_buffer");
    api->spine_reprojection(GP(views), GP(holder), (uint32_t)view, GP(depth));
}
PATCH_FUNC(0x802a81e0, word(0xd503237f), body(0x8616e5acd2e255ce), aapcs, none, shading_rate_image_draw, orig,
           as(x0, part), as(x1, holder), as(w2, slot), as(x3, view), as(x4, config), as(x5, texture_b), as(x6, texture_d), as(w7, has_surface)) {
    const hr_host_api *api = spine();
    if (!api) {
        guest_orig(orig, part, holder, slot, view, config, texture_b, texture_d, has_surface);
        return;
    }
    static volatile int32_t n;
    count_call(&n, "shading_rate_draw");
    api->spine_shading_rate_image(GP(part), GP(holder), GP(view), GP(config), GP(texture_b), GP(texture_d), (uint32_t)has_surface);
}
