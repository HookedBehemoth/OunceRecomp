/* The direct back end's list calls on the host's side (renderer/api/vk_list_api.h + renderer/api/gpu_cmd_api.h).
   Direct mode is the only mode (rx_backend.c loads ounce_renderer.so). runtime/nvn_native.c calls rx_cmd() directly
   on the recording thread, with the list's kind from gpu_classify. */
#ifndef OUNCE_HOST_DIRECT_H
#define OUNCE_HOST_DIRECT_H
#include <stdint.h>
#include "hos.h"
#include "vk_list_api.h"
#include "gpu_cmd_api.h"

typedef struct {
    void *(*list_begin)(const gpu_list_info *info);
    void (*list_call)(void *list, void *const *callees, uint32_t n);
    void (*list_end)(void *list);
    void (*list_released)(void *list);
    void (*submit)(uint64_t queue, void *const *lists, uint32_t n);
    void (*queue_wait_fence)(uint64_t queue, uint64_t fence);
    void (*present_queue)(uint64_t queue);
    /* prepared assets: games/oot/patches/assets.c's loader hooks and game patches */
    int (*assets_open)(const char *dir);
    int (*asset_load)(const gpu_asset_key *k);
    void (*asset_rebind)(const void *tex);
    void (*asset_pool)(uint64_t lo, uint64_t hi);
    void (*texels)(uint32_t source, const void *tex, unsigned level, unsigned layer0, const void *region, const void *src,
                   uint64_t row, uint64_t img);
    /* the format table by pass key: the job recorder's question, the game's inline path */
    int (*pass_known)(uint64_t key);
    void (*pass_inline)(void *list, uint64_t key);
    /* the host's upscale (runtime/upscale.c) */
    void (*upscale)(void *list, const gpu_upscale_args *a);
    /* shots of the presented frame */
    void (*shots)(const char *dir, int every);
    /* the transient pool (rt_slots.c; renderer/api/vk_list_api.h) */
    int (*transient_pool)(uint64_t lo, uint64_t hi);
    uint64_t (*image_need)(const void *desc, uint64_t *align);
    void (*transient_slot)(uint64_t gpu, uint64_t cap);
    void (*target_given)(const void *tex);
    void (*host_event)(const char *reason, const char *what);
    void (*texture_cached)(const void *tex, int cached);
    void (*measure)(uint32_t presents);   /* the GPU's time by pass over the next presents (renderer/vk_passtime.h) */
    int64_t (*vram_free)(void);   /* free VRAM, the driver's figure */
    /* (hr's capture) what a texture / sampler descriptor id holds (renderer/vk_pool.cpp pool_texture_info / pool_sampler_info) */
    int (*pool_texture)(int id, char *name, int cap, uint32_t *words);
    int (*pool_sampler)(int id, void *nvn_samp_par);
    void (*vram_textures)(int64_t out[3]);   /* the process's texture bytes, VRAM heap size, its usage (gpu_vram_textures) */   /* a texture released to agl's LRU cache (1), taken back (0) */
} gpu_fns;

/* rx_backend.c: the library's list calls in direct mode (loaded at the first call, from any thread), NULL otherwise */
const gpu_fns *rx_direct(void);
/* rx_backend.c: an optional entry of the back end's library by its name (NULL: none, or not loaded), e.g.
   gpu_compare_sink (renderer/vk_fence.cpp) */
void *rx_direct_sym(const char *name);
/* rx_backend.c: the direct, typed Vulkan command-recording table (renderer/api/gpu_cmd_api.h) */
const GpuCmdApi *rx_cmd(void);

/* render_lists.c: the kind of a recording BeginRecording begins (c: the guest's registers there): the one the game's patches
   named for this thread (gpu_name_next_list), else PACKET; fills kind, load_kind, lr and fp */
void gpu_classify(Ctx *c, gpu_list_info *info);
/* render_lists.c: the kind (GPU_LIST_*) and load kind of the next recording this thread begins */
void gpu_name_next_list(uint32_t kind, uint32_t load_kind);

/* nvn_native.c: the back end's open list of a guest command buffer */
void *cmd_list(uint64_t cmd);
/* texwatch.c : debug.texwatch, CPU writes into texture storage (diagnosis): nvn_native.c's texture
   initialization and release, nn_fs.c's reads into guest memory, the present's line */
int texwatch_on(void);
void texwatch_created(const void *nvn_texture, uint64_t init_lr);
void texwatch_released(const void *nvn_texture);
void texwatch_kernel_write(uint64_t guest, uint64_t n, const char *what);
void texwatch_frame(void);
/* (debug.guestlog / debug.watch) a named root a patch sets: "$name" in an expression is its last value (0 until set) */
void texwatch_root_set(const char *name, uint64_t value);
#endif
