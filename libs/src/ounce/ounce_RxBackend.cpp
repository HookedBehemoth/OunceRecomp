/* The direct back end and the rx_* calls the host makes (renderer/api/vk_api.h). */
#include "game_hooks.h"
#include "hos.h"
#include "os.h"
#include "renderer.h"
#include "vk_api.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {

uint8_t* hos_gpu_ptr(uint64_t va, uint64_t* avail);
void nvn_texture_site(uint64_t out[2]);
int nvn_guest_frames(uint64_t* out, int n);
int nvn_gpu_read(uint64_t gpu, void* dst, uint64_t n);
int nvn_gpu_write(uint64_t gpu, const void* src, uint64_t n);
uint64_t nvn_gpu_address_limit(void);
void nvn_tex_layout(const nvn_texdesc* d, nvn_texlayout* o);
uint64_t nvn_tex_level_offset(const nvn_texdesc* d, unsigned level);
int nvn_fmt_bpb(int format, int* bw, int* bh);
int nvn_depth_minus_w(void);
uint64_t hos_reserved_cpus(void);
extern float hos_aspect_ratio;
uint32_t hos_pad_raw(void);
int hos_binding(int set, int button, int slot);
int hos_mic_count(void);
const char* hos_mic_name(int index);
void hos_mic_select(int mode, const char* name, int index);
void hos_bind(int set, int button, int slot, int code);
int hos_mouse_pointer(MkwVkPointer* out);
int hos_sdl_gyro_status(void);
extern const char* hos_romfs_dir;
int hos_bench_on(void);

}  // extern "C"

namespace {

void HostLog(const char* line) { hos_log("%s", line); }
void HostFreePages(uint32_t* pages) { std::free(pages); }
float HostAspectRatio(void) { return hos_aspect_ratio; }
const char* HostRomfsDir(void) { return hos_romfs_dir; }
int64_t HostSettingInt(int id) { return setting_int(static_cast<setting_id>(id)); }
double HostSettingFloat(int id) { return setting_float(static_cast<setting_id>(id)); }
const char* HostSettingStr(int id) { return setting_str(static_cast<setting_id>(id)); }
int HostSettingGiven(int id) { return setting_given(static_cast<setting_id>(id)); }

const MkwVkHost g_vk_host = {
    HostLog,          hos_mapped_range,     hos_gpu_ptr,        nvn_gpu_read,
    nvn_gpu_write,    nvn_gpu_address_limit, HostFreePages,     hos_ticks,
    hos_now_ns,       nvn_tex_layout,       nvn_tex_level_offset, nvn_fmt_bpb,
    nvn_tex_level_tiles, nvn_tex_linear_stride, nvn_depth_minus_w, hos_reserved_cpus,
    hos_pad_raw,      hos_binding,          hos_bind,           HostAspectRatio,
    nullptr,          hos_mouse_pointer,    hos_mic_count,      hos_mic_name,
    hos_mic_select,   hos_sdl_gyro_status,  hos_log_flush,      game_prompts_face,
    HostRomfsDir,     HostSettingInt,       HostSettingFloat,   HostSettingStr,
    HostSettingGiven, nvn_texture_site,     nvn_guest_frames,
};

const MkwVkRenderer* g_vk = nullptr;
const GpuCmdApi* g_renderer_cmd_api = nullptr;

void PrecompileProgress(int done, int of, int made, int kept, int failed) {
    std::printf("@@shaders %d %d %d %d %d\n", done, of, made, kept, failed);
    std::fflush(stdout);
}

}  // namespace

extern "C" {

void rx_load(void) {
    g_renderer_cmd_api = gpu_cmd_api();
    if (!g_renderer_cmd_api) hos_fatal(nullptr, "rx: the renderer returned a null gpu_cmd_api");
#define NEED_CMD(f) \
    if (!g_renderer_cmd_api->f) hos_fatal(nullptr, "rx: the renderer's gpu_cmd_api has no %s", #f);
    GPU_CMD_API_ENTRIES(NEED_CMD)
#undef NEED_CMD
}

const GpuCmdApi* rx_cmd(void) {
    if (!g_renderer_cmd_api) hos_fatal(nullptr, "rx: gpu_cmd_api used before rx_load");
    return g_renderer_cmd_api;
}

int rx_start(void* hwnd) {
    if (*setting_str(SET_SHOTS)) gpu_shots(setting_str(SET_SHOTS), static_cast<int>(setting_int(SET_SHOT_EVERY)));
    const MkwVkRenderer* r = mkwvk_init(&g_vk_host);
    if (!r) hos_fatal(nullptr, "rx: the direct back end made no device");
#define NEED(f) \
    if (!r->f) hos_fatal(nullptr, "rx: the renderer's table has no %s", #f);
    NEED(start) NEED(resize) NEED(describe) NEED(stats) NEED(nvn_fence) NEED(nvn_pushed) NEED(nvn_replayed) NEED(nvn_wait)
    NEED(wait_writebacks_reading) NEED(nvn_finish) NEED(nvn_present) NEED(nvn_register_texture) NEED(nvn_register_sampler)
    NEED(nvn_set_texture_pool_size) NEED(nvn_texture_released) NEED(nvn_program_released) NEED(nvn_read_texels)
    NEED(nvn_write_texels) NEED(nvn_invalidate) NEED(nvn_pool_created) NEED(nvn_texture_created) NEED(nvn_event_signal)
    NEED(nvn_fence_q) NEED(nvn_program_set) NEED(nvn_pool_create) NEED(nvn_pool_destroy)
#undef NEED
    int w = 0, h = 0;
    if (!hwnd && std::sscanf(setting_str(SET_WINDOW_SIZE), "%dx%d", &w, &h) == 2 && w >= 64 && h >= 64) r->resize(w, h);
    if (!r->start(hwnd)) hos_fatal(nullptr, "rx: the direct back end did not start");
    g_vk = r;
    return 1;
}

int rx_precompile(void) {
    rx_load();
    return mkwvk_precompile(&g_vk_host, PrecompileProgress);
}

void rx_resize(int width, int height) { g_vk->resize(width, height); }
const char* rx_describe(void) { return g_vk->describe(); }
void rx_stats(int64_t* draws, int64_t* skipped, int64_t* pipelines) {
    *draws = *skipped = *pipelines = 0;
    g_vk->stats(draws, skipped, pipelines);
}
uint64_t rx_nvn_fence(void) { return g_vk->nvn_fence(); }
uint64_t rx_nvn_fence_q(uint64_t queue) { return g_vk->nvn_fence_q(queue); }
uint64_t rx_nvn_pushed(void) { return g_vk->nvn_pushed(); }
uint64_t rx_nvn_replayed(void) { return g_vk->nvn_replayed(); }
int rx_nvn_wait(uint64_t fence, uint64_t timeout_ns) { return g_vk->nvn_wait(fence, timeout_ns); }
void rx_wait_writebacks_reading(const void* p, uint64_t n) { g_vk->wait_writebacks_reading(p, n); }
void rx_nvn_finish(void) { g_vk->nvn_finish(); }
void rx_nvn_present(const nvn_tex* t, const int crop[4]) { g_vk->nvn_present(t, crop); }
void rx_nvn_register_texture(int id, const nvn_tex* t, const nvn_view* v) { g_vk->nvn_register_texture(id, t, v); }
void rx_nvn_register_sampler(int id, const nvn_samp_par* p) { g_vk->nvn_register_sampler(id, p); }
void rx_nvn_set_texture_pool_size(int n) { g_vk->nvn_set_texture_pool_size(n); }
void rx_nvn_texture_released(const nvn_tex* t) { g_vk->nvn_texture_released(t); }
void rx_nvn_texture_created(const nvn_tex* t) { g_vk->nvn_texture_created(t); }
void rx_nvn_program_released(const nvn_prog* p) { g_vk->nvn_program_released(p); }
void rx_nvn_program_set(const nvn_prog* p) { g_vk->nvn_program_set(p); }
void* rx_nvn_pool_create(uint64_t gpu, void* storage, uint64_t size, uint32_t flags, int role, const char* by, int* cls) {
    return g_vk->nvn_pool_create(gpu, storage, size, flags, role, by, cls);
}
void rx_nvn_pool_destroy(uint64_t gpu, uint64_t size) { g_vk->nvn_pool_destroy(gpu, size); }
void rx_nvn_pool_upload(uint64_t gpu, uint64_t size) { g_vk->nvn_pool_upload(gpu, size); }
void rx_nvn_read_texels(const nvn_tex* t, unsigned level, unsigned layer0, const NVNcopyRegion* r, uint8_t* dst,
                        size_t row, size_t img) {
    g_vk->nvn_read_texels(t, level, layer0, r, dst, row, img);
}
void rx_nvn_write_texels(const nvn_tex* t, unsigned level, unsigned layer0, const NVNcopyRegion* r, const uint8_t* src,
                         size_t row, size_t img) {
    g_vk->nvn_write_texels(t, level, layer0, r, src, row, img);
}
void rx_nvn_invalidate(uint64_t gpu, uint64_t size) { g_vk->nvn_invalidate(gpu, size); }
void rx_nvn_event_signal(uint64_t gpu, uint32_t value) { g_vk->nvn_event_signal(gpu, value); }
void rx_nvn_pool_created(uint64_t gpu, uint64_t size) { g_vk->nvn_pool_created(gpu, size); }

}  // extern "C"
