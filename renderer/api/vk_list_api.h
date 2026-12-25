/* The direct back end's lists, queues, events and present, which libs' nn::gfx classes call directly (the renderer is
   linked into the executable). The object layer is renderer/api/rx_nvn.h's rx_nvn_*.

   A list is begun, filled and ended on one recording thread at a time (game workers, concurrently with other lists),
   held and released from any thread, and submitted from any thread. */
#ifndef OUNCE_DIRECT_API_H
#define OUNCE_DIRECT_API_H
#include <stdint.h>
#include "rx_nvn.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { GPU_LIST_PACKET, GPU_LIST_LOAD, GPU_LIST_JOB, GPU_LIST_LAYER, GPU_LIST_GATE, GPU_LIST_COMPUTE, GPU_LIST_HEAD,
       GPU_LIST_IMMEDIATE, GPU_LIST_KINDS };   /* IMMEDIATE: a one-shot list the game submits itself and waits for */
enum { GPU_LOAD_LIST_KINDS = 5 };              /* (load_kind is less) */
typedef struct gpu_list_info {
    uint32_t kind;        /* GPU_LIST_* (nn::gfx::CommandListKind); PACKET = not classified (counted, logged once) */
    uint32_t load_kind;   /* GPU_LIST_LOAD: what it holds (nn::gfx::LoadListKind) */
    uint64_t lr;          /* a guest return address for the logs: 0, libs' lists have none */
    uint64_t pass_key;    /* GPU_LIST_JOB: the recorder's pass key pointer (docs/direct/jobs.md) */
} gpu_list_info;

/* Command recording goes through renderer/api/gpu_cmd_api.h's typed entry points directly. */
void *gpu_list_begin(const gpu_list_info *info);                         /* recording thread */
void  gpu_list_call(void *list, void *const *callees, uint32_t n);       /* CallCommands / CopyCommands, in order */
void  gpu_list_end(void *list);                                           /* complete; valid until released */
/* A list's holders are counted: who began it is the first; each lets go of it once (any thread). A list called by another
   and a submission hold it themselves */
void  gpu_list_hold(void *list);
void  gpu_list_released(void *list);
/* the lists begun and the calls of lists since the start (a benchmark's rows) */
void  gpu_list_counts(int64_t *begun, int64_t *called);

/* The engine's queues: what is submitted to one runs in the order submitted, what is on two only as events order it. A
   queue lives until the process ends. Any thread, each call */
typedef struct gpu_queue gpu_queue;
gpu_queue *gpu_queue_create(void);
void gpu_queue_submit(gpu_queue *queue, void *const *lists, uint32_t n);   /* in the lists' order */
/* A present in its queue's order: t to the screen (crop: x, y, w, h; w = 0 whole) */
void gpu_queue_present(gpu_queue *queue, const nvn_tex *t, const int crop[4]);
/* A fence: everything submitted to the queue so far (never 0). Waited for: 1 reached, 0 timed out */
uint64_t gpu_queue_fence(gpu_queue *queue);
int gpu_fence_wait(uint64_t fence, uint64_t timeout_ns);
/* everything submitted so far to every queue done, its reports in memory */
void gpu_finish(void);

/* An event: a value that a list or the CPU sets and a list waits for (gpu_cmd_api.h's gpu_signal_event, gpu_wait_event). It
   lies in the engine's object, zero when made, and outlives the lists that name it */
enum { GPU_EVENT_UNSIGNALLED, GPU_EVENT_BY_CPU, GPU_EVENT_BY_GRAPHICS, GPU_EVENT_BY_COMPUTE };
typedef struct gpu_event {
    uint32_t value;
    uint32_t by;            /* GPU_EVENT_*: who set it last */
    uint64_t timeline;      /* BY_GRAPHICS, BY_COMPUTE: that queue's timeline value the setter's work ends at */
} gpu_event;
/* set by the CPU, in order with the submits */
void gpu_event_signal(gpu_event *event, uint32_t value);
uint32_t gpu_event_value(const gpu_event *event);

/* Prepared assets. The host's loader hooks name each texture load's BNTX texture;
   the back end makes that texture's image from the prepared store (ounce tool textures) when it is initialized,
   filled on the initializing thread. Any thread (the game's loaders). */
typedef struct gpu_asset_key {
    const void *tex;               /* the NVNtexture the load initializes next (host pointer of the guest object) */
    const char *name;              /* the BRTI's name (UTF-8, name_len bytes); NULL: the data is not from a BNTX */
    uint32_t name_len;
    uint32_t format, width, height, layers, mips, image_size;   /* BRTI +0x1c, +0x24, +0x28, +0x30, +0x16, +0x50 */
    uint32_t index, data_offset;   /* the texture's index in its BNTX; mip 0's offset in the BNTX (0: not known, data given) */
    uint32_t path;                 /* GPU_ASSET_LOAD / _INPLACE (logs) */
    const void *data;              /* data_offset 0: mip 0's bytes in the decompressed file (host pointer): the record whose
                                      data offset back from it is its BNTX's header is the one */
    const void *same_as;           /* GPU_ASSET_SAME: the NVNtexture whose load's content this texture has (an
                                      alias's target, docs/direct/texture-streaming.md) */
} gpu_asset_key;
enum { GPU_ASSET_LOAD = 1, GPU_ASSET_INPLACE = 2, GPU_ASSET_REBIND = 3, GPU_ASSET_SAME = 4, GPU_ASSET_CPU = 5 };
/* (REBIND: a record found replaces the link; none: the link stays, armed as by gpu_asset_rebind. SAME : a load with no
   data whose texels are another texture's, same_as: it takes that texture's link (its record or its plain image) when the
   descriptors agree; the host's game patch names it (the alias's target, read from the alias's chain). CPU: a texture
   whose texels the game's code made (agl's TextureInfo path: a default such as DummyTexNotFound), not in the store: a
   plain image, filled by the patch's GPU_TEXELS_CPU upload after its initialization) */
int  gpu_assets_open(const char *dir);              /* the store's folder (index.bin, pack_NNN.bin): its textures, 0 none */
int  gpu_asset_load(const gpu_asset_key *k);        /* 1: a prepared record; 0: the texture gets the placeholder (named) */
void gpu_asset_rebind(const void *tex);             /* tex is initialized again over new storage (the same record) */
void gpu_asset_pool(uint64_t lo, uint64_t hi);      /* the asset heap's pool (pool 127): its textures need a load */
/* texels from the CPU that no NVN call carries (game patches): an NVNcopyRegion of tex's level and first layer from
   src (row bytes, layer bytes; 0: packed); src NULL: none to give (the placeholder content, counted) */
enum { GPU_TEXELS_TERRAIN = 1, GPU_TEXELS_GLYPH = 2, GPU_TEXELS_FILE = 3, GPU_TEXELS_TERRAIN_KEPT = 4, GPU_TEXELS_CPU = 5 };
/* (FILE: a prepared file's linear texels. CPU: texels the game's code writes, handed over at the writer.
   TERRAIN_KEPT: a tile's bytes the storage still holds, for a texture initialized there again: taken only into an image nothing has written) */
void gpu_texels(uint32_t source, const void *tex, unsigned level, unsigned layer0, const void *region, const void *src,
                uint64_t row, uint64_t img);

/* The format table by pass key. The job recorder's entry asks whether a key's formats
   are known: 1, the job records one rendering secondary with them; 0, the recorder takes the game's own early return and the
   layer list draws the pass through the game's inline path, which gpu_pass_inline names (the list's targets set then give the
   key its formats). A layer list's call of a job notes them too */
int  gpu_pass_known(uint64_t key);
/* the GPU's time by pass over the next presents
   (renderer/vk_passtime.h, ounce profile) */
void gpu_measure(uint32_t presents);
void gpu_pass_inline(void *list, uint64_t key);

/* The transient pool (docs/direct/transient-pool.md). The game's transient render targets (agl's
   DynamicTextureAllocator) live in one range of storage addresses that the host names once, before the first texture is
   initialized in it: the back end allocates that many bytes of device memory then, and never again for these targets. A
   texture initialized in the range gets an image bound in that memory at its storage offset; images whose ranges overlap
   share memory as the targets do on the console, and the one claimed last (initialized, or given out by the allocator)
   owns the range.
     gpu_transient_pool   the range [lo, hi) of storage addresses; 1 made
     gpu_image_need       the bytes (and alignment) an image of a texture of this nvn_texdesc needs in the pool: the host
                          sizes the game's blocks and its slots by it (0: no image of it)
     gpu_transient_slot   the slot at storage address gpu has cap bytes, told before the texture is initialized there: an
                          image that needs more is not bound (a strict event, the placeholder)
     gpu_target_given     the game's allocator gave the target out (tex: its nvn_tex): its image claims its range if
                          another has owned memory of it since
     gpu_host_event       an event of the host's for strict mode (reason: a fixed string) */
int gpu_transient_pool(uint64_t lo, uint64_t hi);
/* The pool's device memory is allocated in blocks of this many bytes of the range, each when the first image is bound in it:
   an image never crosses a block's edge (the host places its slots so), and one larger than a block is not bound */
#define GPU_TRANSIENT_BLOCK (128ull << 20)
uint64_t gpu_image_need(const void *desc, uint64_t *align);
void gpu_transient_slot(uint64_t gpu, uint64_t cap);
void gpu_target_given(const void *tex);
void gpu_host_event(const char *reason, const char *what);
int64_t gpu_vram_free(void);   /* free VRAM in bytes as the driver sees it (budget minus usage of the device-local heap,
                                  plus images already waiting to be destroyed), sampled once a present; -1 not yet */
void gpu_vram_textures(int64_t out[3]);   /* this process's own figures, sampled once a present (-1 not yet): [0] the texture
                                             images' bytes (the store's) on the device-local heaps, less those waiting to be
                                             destroyed; [1] the largest device-local heap's size; [2] this process's usage of it */
void gpu_texture_cached(const void *tex, int cached);   /* agl released tex to its LRU cache (1: still registered,
                                                          its texels kept) or took it back (0); counted, nothing evicted */

/* The host's upscale (runtime/upscale.h): a spatial upscale recorded into the list where the game's own upscaler would run,
   outside a rendering. src_id names a 2D texture of the texture pool (sampled at src_w x src_h, its top left), dst_id a 2D
   image of the same pool (written at dst_w x dst_h). Ordered after the work before it (the colour's rendering) and before
   the work after it, as the list's dispatches are. One filter a call; a filter the back end does not have is counted and
   records nothing (strict: an event) */
enum { GPU_UPSCALE_BILINEAR = 1, GPU_UPSCALE_CATMULL_ROM = 2 };
typedef struct gpu_upscale_args {
    uint32_t filter;                   /* GPU_UPSCALE_* */
    uint32_t src_id, src_w, src_h;
    uint32_t dst_id, dst_w, dst_h;
    float sharpness;                   /* (the game's parameter: no filter of these reads it) */
} gpu_upscale_args;
void gpu_upscale(void *list, const gpu_upscale_args *a);

/* Shots of the presented frame: every `every` presents a 1280x720 PNG of what is shown, <dir>/vk_<present>.png (the
   host's shots / shot_every). Called once, before the renderer starts */
void gpu_shots(const char *dir, int every);
/* The shots' anchor is reached (runtime/scenario.c: Link first in play with shots_from=in_play, the scenario's anchor
   command with shots_from=scenario): the shots count from the next present */
void gpu_shots_anchor(void);

#ifdef __cplusplus
}
#endif
#endif
