/* The translated frame's interface in the game's process (docs/graphics/hr-in-process.md), all of it linked into the game's
   executable: the functions of hrhost/ (C++) that the game's patches (C: games/oot/patches/frame_spine*.c, ...) call, and
   below them the functions of the game's patches that hrhost/ calls. Plain C with no runtime or renderer/ types. */
#ifndef HR_HOST_H
#define HR_HOST_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* ---- hr.compare (renderer/vk_fence.h): at the chosen present the renderer reads back each selected target of the frame.
   Every pointer is valid during the call only. */
typedef struct {
    uint8_t stage;               /* the NVN stage: 0 VS, 1 FS (as the drawlog / blockdump number them), 5 compute */
    uint8_t kind;                /* 0 a uniform block (constant bank), 1 a storage buffer */
    uint16_t slot;               /* the bank (c0..c17) or the storage binding */
    uint32_t size;               /* bytes: with bytes, their count (the range the program reads, at most the bound
                                    size); without, the bound size */
    uint64_t address;            /* the guest GPU address (a key only) */
    const uint8_t *bytes;
} hr_cmp_binding;
typedef struct {
    uint32_t ls, dn;             /* the drawlog / blockdump key */
    uint64_t keys[2];            /* the VS (or mesh) and FS code keys, as the drawlog writes them (0: none) */
    uint32_t count, instances;   /* the index (or vertex) count and the instance count */
    uint32_t nbindings;
    const hr_cmp_binding *bindings;
} hr_cmp_draw;
typedef struct {
    int64_t present;             /* the fence frame (the present the engine's frame is shown at, as debug.dump counts) */
    const char *name;            /* the target's name: "sky_lut", "nld", "fog_pre_before", "scene", ... */
    uint32_t step;               /* the pass's frame step (index.tsv step) */
    uint64_t program;            /* the pass's last program key (List::pass last_prog) */
    char att[4];                 /* "c0".."c7" or "d0" */
    uint32_t format;             /* the attachment's VkFormat */
    uint32_t width, height, level, layer;   /* the extent of that level */
    const void *texels;          /* the level / layer's texels in that format, rows tightly packed (depth: the depth aspect,
                                    D32 as float, D24 in the low 24 bits of a uint32, D16 as uint16) */
    uint64_t texel_bytes;
    uint64_t hash;               /* XXH64 (seed 0) over texels[0..texel_bytes) */
    uint32_t ndraws;
    const hr_cmp_draw *draws;    /* the draws that wrote the target in its pass, in draw order */
} hr_cmp_target;
/* ---- the translated frame (libs, docs/graphics/seam/frame-spine.md): called instead of the game's functions, on the
   game's threads and objects. The NVN functions are the renderer's, as the game calls them */
#ifdef __cplusplus
namespace engine { struct Addresses; }
typedef engine::Addresses spine_addresses;
#else
typedef struct spine_addresses spine_addresses;
#endif
void hr_host_spine_setup(const spine_addresses *addresses);
void hr_host_spine_record_frame(uint32_t parts);
void hr_host_spine_ui_constants_memory(void *memory, void *heap, const void *sizes);
void hr_host_spine_ui_constants_swap(void *memory);
void hr_host_spine_ui_glyphs_plot(void *texture, const void *picture, void *place, int missing, const void *style, const void *sizes, int character);
int hr_host_spine_ui_glyphs_end_plots(void *texture);
/* (the check) the texels that are plotted, at a row */
void hr_host_spine_gfx_pool_init(void *pool, void *device, const void *info);
int32_t hr_host_spine_vfx_system_entry_resource(void *system, const void *data, int32_t id, const char *name, uint64_t name_len,
                                                  uint64_t user_data);
uint32_t hr_host_spine_vfx_handle_is_alive(const void *handle);
void hr_host_spine_frame(int64_t present);   /* (each present: spine_calls.cpp) */
/* (the drawing helpers: spine_draw.cpp) */
/* (the resource system: game_resource.cpp) */
/* (the texture manager: game_texture.cpp) */
void *hr_host_spine_texres_request(void *mgr, const void *req, uint32_t flags, uint32_t *status);
/* agl::TextureDataMgr (libs/src/agl/agl_TextureData.cpp, agl_TextureReplace.cpp, agl_TextureDataMgrInit.cpp) */
/* aglTextureDataMgr::CompactibleHeap (hrhost/game_texture.cpp) */
typedef struct {   /* (agl::DynamicTexturePlaces::Counts) */
    uint64_t allocations, placed, slots_made, evicted, outside, parked, given_again, released, stolen;
    uint64_t slot_size, peak_slot_size, range_size, backed_size, peak_held_size;
    uint32_t slots, used_slots, parked_now;
} hr_texture_places;
void hr_host_spine_texture_places_present(void);   /* (at each present) */
void hr_host_spine_texture_places(hr_texture_places *out);
/* (the submits: spine_submit.cpp) */
void hr_host_spine_submit_counts(uint32_t counts[12]);   /* (agl::SubmitCounts) */
void hr_host_spine_window_init_buffers(void *window, void *heap);
void hr_host_spine_fluid(void *fluid, const void *scene, const void *view, void *random);
void hr_host_spine_render_job(void *queue, void *holder, void *pool, const void *key, void *pass, const void *range,
                              void *inline_arg);

/* ---- what hrhost/ calls in the game's patches (C; hrhost/game_call.h CALL_HOST counts each call). The settings, the log
   and the runtime's own functions it calls directly (hos.h, settings.h, upscale.h; engine_Calls.h's hr_engine_*) */
float hr_host_fixed_render_scale(void);
void hr_host_dynamic_resolution_ran(void);
uint64_t hr_host_picture_size(void);
uint32_t hr_host_display_refresh_wanted(void *settings);
uint64_t hr_host_window_frame_size(void);
float hr_host_sun_shadow_scale(void);
uint64_t hr_host_atomic_monitor(const void *value);
void hr_host_atomic_wait(const void *value, uint64_t monitor);
void hr_host_atomic_notify_all(const void *value);
void hr_host_adjust_viewport(int32_t *x, int32_t *y, uint32_t *width, uint32_t *height);
uint32_t hr_host_park_frames(void);
uint32_t hr_host_park_fill(void);
float hr_host_local_shadow_scale(void);
float hos_render_scale_chosen(void);   /* (the render scale setting's value, as the game patches' frame rate code reads it) */
/* the texture manager's events for the back end (games/oot/patches/texdata.c, assets.c; libs/include/agl/agl_TextureData.h) */
uint32_t hr_host_texture_load(void *data, const void *texels, uint32_t made_by_game);
void hr_host_texture_initialized(void *data, const void *texels, uint32_t made_by_game);
void hr_host_texture_rebind(void *data, const void *description);
void hr_host_texture_moving(const void *nvn_texture);
void hr_host_texture_cached(void *data, uint32_t cached);
void hr_host_texture_destroyed(void *data);
uint64_t hr_host_texture_eviction_threshold(uint64_t heap_free, uint64_t threshold);
void hr_host_texture_pools_begin(void);
void hr_host_texture_pools_end(void);
void hr_host_texheap_copy(uint64_t to, uint64_t from, uint64_t size);   /* a compaction's copy */

#ifdef __cplusplus
}
#endif
#endif