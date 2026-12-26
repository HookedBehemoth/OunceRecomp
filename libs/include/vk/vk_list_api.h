/* The direct back end's assets, transient pool, upscale and shots, which libs calls directly */
#ifndef OUNCE_DIRECT_API_H
#define OUNCE_DIRECT_API_H
#include <stdint.h>
#include "rx_nvn.h"

#ifdef __cplusplus
extern "C" {
#endif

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
/* (REBIND: a record found replaces the link; none: the link stays, armed. SAME : a load with no
   data whose texels are another texture's, same_as: it takes that texture's link (its record or its plain image) when the
   descriptors agree; the host's game patch names it (the alias's target, read from the alias's chain). CPU: a texture
   whose texels the game's code made (agl's TextureInfo path: a default such as DummyTexNotFound), not in the store: a
   plain image, filled by the patch's GPU_TEXELS_CPU upload after its initialization) */
int  gpu_assets_open(const char *dir);              /* the store's folder (index.bin, pack_NNN.bin): its textures, 0 none */
int  gpu_asset_load(const gpu_asset_key *k);        /* 1: a prepared record; 0: the texture gets the placeholder (named) */
void gpu_asset_pool(uint64_t lo, uint64_t hi);      /* the asset heap's pool (pool 127): its textures need a load */
/* what vk::UploadTexels takes its texels from */
enum { GPU_TEXELS_TERRAIN = 1, GPU_TEXELS_GLYPH = 2, GPU_TEXELS_FILE = 3, GPU_TEXELS_TERRAIN_KEPT = 4, GPU_TEXELS_CPU = 5 };
/* (FILE: a prepared file's linear texels. CPU: texels the game's code writes, handed over at the writer.
   TERRAIN_KEPT: a tile's bytes the storage still holds, for a texture initialized there again: taken only into an image nothing has written) */

/* The transient pool (docs/direct/transient-pool.md). The game's transient render targets (agl's
   DynamicTextureAllocator) live in one range of storage addresses that the host names once, before the first texture is
   initialized in it. A texture initialized in the range gets an image bound in that memory at its storage offset; images whose ranges overlap
   share memory as the targets do on the console, and the one claimed last (initialized, or given out by the allocator)
   owns the range.
     gpu_transient_pool   the range [lo, hi) of storage addresses, once
     gpu_transient_slot   the slot at storage address gpu has cap bytes, told before the texture is initialized there: an
                          image that needs more is not bound (a strict event, the placeholder)
     gpu_host_event       an event of the host's for strict mode (reason: a fixed string) */
void gpu_transient_pool(uint64_t lo, uint64_t hi);
/* The pool's device memory is allocated in blocks of this many bytes of the range, each when the first image is bound in it:
   an image never crosses a block's edge (the host places its slots so), and one larger than a block is not bound */
#define GPU_TRANSIENT_BLOCK (128ull << 20)
void gpu_transient_slot(uint64_t gpu, uint64_t cap);
void gpu_host_event(const char *reason, const char *what);
int64_t gpu_vram_free(void);   /* free VRAM in bytes as the driver sees it (budget minus usage of the device-local heap,
                                  plus images already waiting to be destroyed), sampled once a present; -1 not yet */
void gpu_vram_textures(int64_t out[3]);   /* this process's own figures, sampled once a present (-1 not yet): [0] the texture
                                             images' bytes (the store's) on the device-local heaps, less those waiting to be
                                             destroyed; [1] the largest device-local heap's size; [2] this process's usage of it */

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

/* The shots' anchor is reached (libs/src/ounce/ounce_Scenario.h: Link first in play with shots_from=in_play, the scenario's anchor
   command with shots_from=scenario): the shots count from the next present */
void gpu_shots_anchor(void);

#ifdef __cplusplus
}
#endif
#endif
