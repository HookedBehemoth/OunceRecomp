/* The direct back end and the rx_* calls the host makes (renderer/api/vk_api.h): ounce_renderer.so, a needed library
   of the executable, its tables taken at rx_load and its device made at rx_start, which the boot calls before any guest
   code runs (runtime/media/display_sdl.c hos_display_start), so every call reaches a started back end. A device that is
   not made or does not start ends the game. */
#include "hos.h"
#include "game_hooks.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "os.h"

#include "vk_api.h"
#include "renderer.h"
#include "crit.h"

/* what the back end is given */
uint8_t *hos_gpu_ptr(uint64_t va, uint64_t *avail);
void nvn_texture_site(uint64_t out[2]);
int nvn_guest_frames(uint64_t *out, int n);
int nvn_gpu_read(uint64_t gpu, void *dst, uint64_t n);
int nvn_gpu_write(uint64_t gpu, const void *src, uint64_t n);
uint64_t nvn_gpu_address_limit(void);
void nvn_tex_layout(const nvn_texdesc *d, nvn_texlayout *o);
uint64_t nvn_tex_level_offset(const nvn_texdesc *d, unsigned level);
int nvn_fmt_bpb(int format, int *bw, int *bh);
int nvn_depth_minus_w(void);
uint64_t hos_reserved_cpus(void);   /* hos_thread.c */
extern float hos_aspect_ratio;      /* hos_main.c: the guest camera aspect applied at startup, or 0 */
uint32_t hos_pad_raw(void);         /* nn_hid.c: the gamepads and the controls, for the Insert menu */
int hos_binding(int set, int button, int slot);
int hos_mic_count(void);            /* nn_audio_in.c: the microphones, for the Insert menu */
const char *hos_mic_name(int index);
void hos_mic_select(int mode, const char *name, int index);
void hos_bind(int set, int button, int slot, int code);

static void host_log(const char *line) { hos_log("%s", line); }
static void host_free_pages(uint32_t *pages) { free(pages); }
static float host_aspect_ratio(void) { return hos_aspect_ratio; }
int hos_mouse_pointer(MkwVkPointer *out);   /* display.c, posix/display_sdl.c */
int hos_sdl_gyro_status(void);   /* pad_sdl.c */
extern const char *hos_romfs_dir;   /* nn_fs.c, set by hos_main.c */
static const char *host_romfs_dir(void) { return hos_romfs_dir; }

#define host_take_key_press NULL
/* (the renderer's settings: renderer/vk_settings.cpp) */
static int64_t host_setting_int(int id) { return setting_int((setting_id)id); }
static double host_setting_float(int id) { return setting_float((setting_id)id); }
static const char *host_setting_str(int id) { return setting_str((setting_id)id); }
static int host_setting_given(int id) { return setting_given((setting_id)id); }
static const MkwVkHost vk_host = {
    host_log, hos_mapped_range, hos_gpu_ptr, nvn_gpu_read, nvn_gpu_write, nvn_gpu_address_limit,
    host_free_pages, hos_ticks, hos_now_ns, nvn_tex_layout,
    nvn_tex_level_offset, nvn_fmt_bpb, nvn_tex_level_tiles, nvn_tex_linear_stride, nvn_depth_minus_w,
    hos_reserved_cpus,
    hos_pad_raw, hos_binding, hos_bind, host_aspect_ratio, host_take_key_press,
    hos_mouse_pointer, hos_mic_count, hos_mic_name, hos_mic_select, hos_sdl_gyro_status, hos_log_flush, game_prompts_face,
    host_romfs_dir, host_setting_int, host_setting_float, host_setting_str, host_setting_given, nvn_texture_site,
    nvn_guest_frames,
};

static const MkwVkRenderer *vk;   /* the back end, once started */

/* The direct back end, ounce_renderer.so: a needed library of the executable (beside it, $ORIGIN; on Windows the DLL's
   import library, delay-loaded), so the loader binds it before main. The table for the object layer, sync and present
   (runtime/renderer.h) holds its functions, so debug.crit and bench can wrap them. Filled at rx_load, before any guest
   code runs. */
static gpu_fns renderer_fns;
static const GpuCmdApi *renderer_cmd_api;
void rx_load(void) {
#define DIRECT_FN(field) renderer_fns.field = gpu_##field;
    DIRECT_FN(list_begin) DIRECT_FN(list_call) DIRECT_FN(list_end) DIRECT_FN(list_released) DIRECT_FN(submit)
    DIRECT_FN(queue_wait_fence) DIRECT_FN(present_queue) DIRECT_FN(assets_open) DIRECT_FN(asset_load) DIRECT_FN(asset_rebind)
    DIRECT_FN(asset_pool) DIRECT_FN(texels) DIRECT_FN(pass_known) DIRECT_FN(pass_inline) DIRECT_FN(upscale) DIRECT_FN(shots)
    DIRECT_FN(transient_pool) DIRECT_FN(image_need) DIRECT_FN(transient_slot) DIRECT_FN(target_given) DIRECT_FN(host_event)
    DIRECT_FN(texture_cached) DIRECT_FN(pool_texture) DIRECT_FN(pool_sampler) DIRECT_FN(vram_free) DIRECT_FN(vram_textures)
    DIRECT_FN(measure)
#undef DIRECT_FN
    renderer_cmd_api = gpu_cmd_api();
    if (!renderer_cmd_api) hos_fatal(NULL, "rx: the renderer returned a null gpu_cmd_api");
#define NEED_CMD(f) \
    if (!renderer_cmd_api->f) hos_fatal(NULL, "rx: the renderer's gpu_cmd_api has no %s", #f);
    GPU_CMD_API_ENTRIES(NEED_CMD)
#undef NEED_CMD
    {   /* (debug.crit= the calls timed, crit.c) */
        void crit_wrap(gpu_fns *f);
        if (crit_wanted()) crit_wrap(&renderer_fns);
        void bench_wrap(gpu_fns *f);   /* (bench: the CPU time in the back end's calls, bench.c) */
        if (hos_bench_on()) bench_wrap(&renderer_fns);
    }
}
const gpu_fns *rx_direct(void) { return &renderer_fns; }
const GpuCmdApi *rx_cmd(void) {
    if (!renderer_cmd_api) hos_fatal(NULL, "rx: gpu_cmd_api used before rx_load");
    return renderer_cmd_api;
}

/* (rx_load first) the back end's device is made and its table is checked whole. The executable and library are
   deployed together, so a missing entry ends the game without compatibility negotiation. */
int rx_start(void *hwnd) {
    if (*setting_str(SET_SHOTS)) rx_direct()->shots(setting_str(SET_SHOTS), (int)setting_int(SET_SHOT_EVERY));   /* (the presented frames as PNGs) */
    const MkwVkRenderer *r = mkwvk_init(&vk_host);
    if (!r) hos_fatal(NULL, "rx: the direct back end made no device");
#define NEED(f) \
    if (!r->f) hos_fatal(NULL, "rx: the renderer's table has no %s", #f);
    NEED(start) NEED(resize) NEED(describe) NEED(stats) NEED(nvn_fence) NEED(nvn_pushed) NEED(nvn_replayed) NEED(nvn_wait)
    NEED(wait_writebacks_reading) NEED(nvn_finish) NEED(nvn_present) NEED(nvn_register_texture) NEED(nvn_register_sampler)
    NEED(nvn_set_texture_pool_size) NEED(nvn_texture_released) NEED(nvn_program_released) NEED(nvn_read_texels)
    NEED(nvn_write_texels) NEED(nvn_invalidate) NEED(nvn_pool_created) NEED(nvn_texture_created) NEED(nvn_event_signal)
    NEED(nvn_fence_q) NEED(nvn_program_set) NEED(nvn_pool_create) NEED(nvn_pool_destroy)
#undef NEED
    int w = 0, h = 0;   /* (no window: the offscreen image takes window_size, as the window would) */
    if (!hwnd && sscanf(setting_str(SET_WINDOW_SIZE), "%dx%d", &w, &h) == 2 && w >= 64 && h >= 64) r->resize(w, h);
    if (!r->start(hwnd)) hos_fatal(NULL, "rx: the direct back end did not start");
    vk = r;
    return 1;
}
/* The game's --precompile: the renderer makes the shader pack's programs into the caches beside the executable, with no
   window and no game; "@@shaders <done> <of> <translated> <kept> <failed>" lines on standard output for the builder */
static void precompile_progress(int done, int of, int made, int kept, int failed) {
    printf("@@shaders %d %d %d %d %d\n", done, of, made, kept, failed);
    fflush(stdout);
}
int rx_precompile(void) {
    rx_load();
    return mkwvk_precompile(&vk_host, precompile_progress);
}
void rx_resize(int width, int height) { vk->resize(width, height); }
const char *rx_describe(void) { return vk->describe(); }
void rx_stats(int64_t *draws, int64_t *skipped, int64_t *pipelines) {
    *draws = *skipped = *pipelines = 0;
    vk->stats(draws, skipped, pipelines);
}
uint64_t rx_nvn_fence(void) { return vk->nvn_fence(); }
uint64_t rx_nvn_fence_q(uint64_t queue) { return vk->nvn_fence_q(queue); }
uint64_t rx_nvn_pushed(void) { return vk->nvn_pushed(); }
uint64_t rx_nvn_replayed(void) { return vk->nvn_replayed(); }
int rx_nvn_wait(uint64_t fence, uint64_t timeout_ns) {
    if (crit_rec) {   /* (debug.crit) */
        const uint64_t t0 = crit_tsc();
        const int r = vk->nvn_wait(fence, timeout_ns);
        crit_span(CRIT_BE_WAIT, t0, crit_tsc(), timeout_ns, (uint64_t)r);
        return r;
    }
    return vk->nvn_wait(fence, timeout_ns);
}
void rx_wait_writebacks_reading(const void *p, uint64_t n) {
    vk->wait_writebacks_reading(p, n);
}
void rx_nvn_finish(void) { vk->nvn_finish(); }
void rx_nvn_present(const nvn_tex *t, const int crop[4]) {
    if (crit_wanted()) {   /* (debug.crit) */
        crit_present();
        if (crit_rec) {
            crit_emit_flush();
            const uint64_t t0 = crit_tsc();
            vk->nvn_present(t, crop);
            crit_span(CRIT_BE_PRESENT, t0, crit_tsc(), 0, 0);
            return;
        }
    }
    vk->nvn_present(t, crop);
}
void rx_nvn_register_texture(int id, const nvn_tex *t, const nvn_view *v) {
    vk->nvn_register_texture(id, t, v);
}
void rx_nvn_register_sampler(int id, const nvn_samp_par *p) {
    vk->nvn_register_sampler(id, p);
}
void rx_nvn_set_texture_pool_size(int n) {
    vk->nvn_set_texture_pool_size(n);
}
void rx_nvn_texture_released(const nvn_tex *t) {
    vk->nvn_texture_released(t);
}
void rx_nvn_texture_created(const nvn_tex *t) {
    vk->nvn_texture_created(t);
}
void rx_nvn_program_released(const nvn_prog *p) { vk->nvn_program_released(p); }
void rx_nvn_program_set(const nvn_prog *p) { vk->nvn_program_set(p); }
/* a pool made (its class, and what nvnMemoryPoolMap returns) or finalized (renderer/vk_memory.cpp) */
void *rx_nvn_pool_create(uint64_t gpu, void *storage, uint64_t size, uint32_t flags, int role, const char *by, int *cls) {
    return vk->nvn_pool_create(gpu, storage, size, flags, role, by, cls);
}
void rx_nvn_pool_destroy(uint64_t gpu, uint64_t size) { vk->nvn_pool_destroy(gpu, size); }
void rx_nvn_pool_upload(uint64_t gpu, uint64_t size) { vk->nvn_pool_upload(gpu, size); }
void rx_nvn_read_texels(const nvn_tex *t, unsigned level, unsigned layer0, const NVNcopyRegion *r, uint8_t *dst,
                        size_t row, size_t img) {
    vk->nvn_read_texels(t, level, layer0, r, dst, row, img);
}
void rx_nvn_write_texels(const nvn_tex *t, unsigned level, unsigned layer0, const NVNcopyRegion *r, const uint8_t *src,
                         size_t row, size_t img) {
    vk->nvn_write_texels(t, level, layer0, r, src, row, img);
}
void rx_nvn_invalidate(uint64_t gpu, uint64_t size) {
    vk->nvn_invalidate(gpu, size);
}
/* (nvn_native.c: the CPU set an event's value) in order with the submits, for the GPU's waits on it */
void rx_nvn_event_signal(uint64_t gpu, uint32_t value) {
    if (crit_rec) {   /* (debug.crit) */
        crit_emit_flush();
        const uint64_t t0 = crit_tsc();
        vk->nvn_event_signal(gpu, value);
        crit_span(CRIT_BE_EVSIG, t0, crit_tsc(), gpu, value);
        return;
    }
    vk->nvn_event_signal(gpu, value);
}
void rx_nvn_pool_created(uint64_t gpu, uint64_t size) {
    vk->nvn_pool_created(gpu, size);
}