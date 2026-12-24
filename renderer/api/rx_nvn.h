/* The native NVN layer: the games' graphics API implemented directly, with no Switch GPU in between.
   runtime/nvn_native.c is the API: objects live in place in the memory the game gives NVN objects, state-only and GPU work
   is recorded as commands in host memory, and the recordings go to the back end (renderer). This header is shared by
   both (C and C++).

   The design follows the MIT-licensed NVN layer of d2r-mobile / MacNativeGames (jhaizhou) on Metal: object layouts, command records, deferred texture binds, recording copies, the driver constant
   buffers' layout.

   Addresses: a GPU address is a guest address for ordinary memory pools (identity map). A virtual pool (NVN sparse
   memory) gets GPU addresses above 4 GB, which no guest pointer can reach, and a page table (64 KiB pages) to the
   physical pools' guest addresses; nvn_gpu_* resolve both. Host pointers in the objects below are only read by us. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "nvn_api.h"
#include "vk_list_api.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NVN_MAGIC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

/* ---- texture storage layout (Tegra X1 block linear; from deko3d) ---- */
typedef struct {
    int target, format, flags, samples;   /* NVNtextureTarget / NVNformat / NVNtextureFlags / samples (0 or 1: one) */
    uint32_t width, height, depth, levels, stride;
    signed int pkg_block_h : 8;           /* packaged layout byte 0 (log2 block height) + 1; 0: the automatic choice */
    unsigned int swizzle_r : 3, swizzle_g : 3, swizzle_b : 3, swizzle_a : 3, swizzle_pad : 12;
} nvn_texdesc;
typedef struct {
    uint64_t size, layer_size;            /* storage bytes, bytes per layer */
    uint32_t align, layers, bpb;          /* alignment, layers, bytes per block */
    unsigned tileH, tileD;                /* block height / depth (log2 GOBs) */
} nvn_texlayout;
void nvn_tex_layout(const nvn_texdesc *d, nvn_texlayout *o);
uint64_t nvn_tex_level_offset(const nvn_texdesc *d, unsigned level);
int nvn_fmt_bpb(int format, int *bw, int *bh);   /* bytes per block (0: unknown format), block width / height */
void nvn_tex_level_tiles(const nvn_texdesc *d, unsigned level, unsigned *tileH, unsigned *tileD);
/* Level 0 of a block-linear texture, every layer and slice, as packed rows into dst (its linear size): src holds the
   storage from its start (n bytes). Returns the bytes written; 0 for a pitch-linear, multisampled or unknown format, or
   when n is short */
uint64_t nvn_tex_level0_linear(const nvn_texdesc *d, const uint8_t *src, uint64_t n, uint8_t *dst);
/* LINEAR_RENDER_TARGET (0x40) is pitch storage even without LINEAR (0x10) */
static inline int nvn_tex_is_linear(const nvn_texdesc *d) { return (d->flags & 0x50) != 0; }
uint32_t nvn_tex_linear_stride(const nvn_texdesc *d);

/* ---- objects (in place in the game's NVN object memory; each fits the reserved size of its type) ---- */
#define NVN_FITS(T, H) _Static_assert(sizeof(T) <= sizeof(H), #T " is larger than " #H)

typedef struct { uint32_t flags; } nvn_dev_builder;
typedef struct { uint32_t magic, flags, origin, depth_mode; } nvn_dev;
typedef struct { void *dev; uint32_t flags; uint64_t cmd_sz, comp_sz, ctl_sz, flush; uint64_t mem, mem_sz; } nvn_queue_builder;
typedef struct { uint32_t magic; uint64_t submits; } nvn_queue;

/* a memory pool: mem = its storage (0: a virtual pool), gpu = its GPU address, cpu = the pointer nvnMemoryPoolMap returns
   (renderer/api/nvn_pool_role.h: the storage, a host-cached pool's Vulkan mapping, or 0), role and cls = its maker's role
   and its class, fixed at its creation. */
typedef struct { void *dev; uint64_t mem; uint64_t size; uint32_t flags; } nvn_pool_builder;   /* mem: guest address */
typedef struct {
    uint32_t magic, flags;
    uint64_t mem;                         /* guest address of the storage (0 for a virtual pool) */
    uint64_t size, gpu;                   /* GPU address: the guest address, or a virtual pool's range above 1 TB */
    uint64_t cpu;                         /* what nvnMemoryPoolMap returns */
    int32_t role, cls;
} nvn_pool;
typedef struct { const nvn_pool *pool; int64_t off; int32_t n; } nvn_dpool;   /* texture / sampler descriptor pool */

typedef struct { void *dev; nvn_pool *pool; int64_t off; uint64_t size; } nvn_buffer_builder;
typedef struct { uint32_t magic; nvn_pool *pool; int64_t off; uint64_t size; } nvn_buffer;

typedef struct {
    void *dev; nvn_texdesc d; nvn_pool *pool; int64_t off;
    uint8_t has_layout, layout[8];
    uint64_t pkg_data;                    /* SetPackagedTextureData (guest address): never copied (nvn_tex.packaged) */
} nvn_tex_builder;
typedef struct {
    uint32_t magic; nvn_texdesc d; uint8_t has_layout, layout[8];
    uint8_t packaged;                     /* initialized with packaged texture data: its texels are the store's or nothing */
    nvn_texlayout L;
    uint64_t gpu;                         /* GPU address of the storage (pool gpu + offset) */
    const nvn_pool *pool; int64_t off;
    uint64_t serial;                      /* one per initialization: the game copies texture objects by value */
} nvn_tex;
/* games reserve 16 bytes for a view on their stack: packed */
typedef struct {
    uint8_t set_levels : 1, set_layers : 1, set_format : 1, set_target : 1, set_swizzle : 1, pad0 : 3;
    uint8_t base_level, nlevels, target; uint16_t min_layer, nlayers; uint16_t format; uint8_t swz[4]; uint8_t pad1[2];
} nvn_view;
_Static_assert(sizeof(nvn_view) == 16, "NVNtextureView is 16 bytes");

typedef struct {
    uint8_t minf, magf, ws, wt, wr, cmp_mode, cmp_func, reduction;
    float lod_min, lod_max, lod_bias, aniso, border[4], lod_snap;
} nvn_samp_par;
typedef struct { void *dev; nvn_samp_par p; } nvn_samp_builder;
typedef struct { uint32_t magic; nvn_samp_par p; } nvn_samp;

/* a program: up to 6 stages, each the shader's code address (GPU) and its control section (guest address) */
typedef struct { uint64_t data, control; } nvn_stage_data;
typedef struct { uint32_t magic, nstage; nvn_stage_data sd[6]; uint64_t serial; } nvn_prog;

typedef struct { uint32_t magic, fenced; uint64_t fence; } nvn_sync;
typedef struct { const nvn_pool *pool; int64_t off; } nvn_event_builder;
typedef struct { uint32_t magic; uint64_t gpu; } nvn_event;   /* gpu: the 32-bit value's address */

typedef struct { void *dev; uint64_t native; int32_t ntex, interval, active; uint64_t tex[4]; } nvn_win_builder;   /* tex: guest addresses */
typedef struct {
    uint32_t magic; int32_t ntex, interval, next, active, crop[4];
    uint64_t tex[4];                      /* (renderer) guest addresses, checked at each use */
    uint64_t presents;
} nvn_win;

/* a command buffer: records go to a growable host buffer (never into the game's command memory) */
/* (renderer) The object is guest memory: the recording buffer's pointers (seg, cur, end) are kept in a host table
   (runtime/nvn_native.c cmd_rec), and the object holds only its slot there, which names the object it belongs to. */
typedef struct {
    uint32_t magic, recording;
    uint32_t slot, slot_pad;              /* the host table's slot (0: none yet) */
    uint64_t guest_flags;                 /* +0x10: NVN 55 inline code writes a dirty flag here */
    uint64_t reserved_18;
    /* NVN 55 headers inline fast paths that read the write pointer at +0x20 and its end at +0x28 (main+0x70644c) and
       emit raw GPU methods when 0x30 bytes fit: ~0 / 0 never fits, so every call takes the API (*Deferred) path */
    uint64_t inline_cur, inline_end;
    uint64_t cb, cb_data;                 /* the memory callback (guest), never called: records live in host memory */
    uint64_t reserved_40;
    uint64_t ctl, ctl_size;               /* control memory the game gave (guest): a handle lives as long as it */
    uint64_t game_size;                   /* command memory the game gave (accounting only) */
    uint64_t cmd_used, ctl_used;
    gpu_list_info list;                   /* what the open list is, or the last one was */
    uint64_t hw_used, hw_start;           /* what the real driver would have used (the game sizes heaps from it) */
} nvn_cmd;
_Static_assert(offsetof(nvn_cmd, guest_flags) == 0x10, "NVN inline dirty flag");
_Static_assert(offsetof(nvn_cmd, inline_cur) == 0x20 && offsetof(nvn_cmd, inline_end) == 0x28, "NVN inline fast path");

/* state objects (the game copies them by value): packed in place */
typedef struct { uint32_t blend_en : 8, logic_op : 4, alpha_func : 4; } nvn_color_st;
typedef struct { uint32_t mask; } nvn_chmask_st;   /* 4 bits a target: r 1 g 2 b 4 a 8 (set: written) */
typedef struct { uint64_t target : 3, src_rgb : 7, dst_rgb : 7, src_a : 7, dst_a : 7, eq_rgb : 3, eq_a : 3; } nvn_blend_st;
typedef struct { uint8_t enable, samples, a2c, a2c_dither, raster_samples, cov_mod, cov2color_en, cov2color_out, sl_en, sl_grid; } nvn_ms_st;
typedef struct { uint32_t cull : 2, front : 1, mode : 2, offset_en : 3; } nvn_poly_st;
typedef struct {
    uint64_t dt : 1, dw : 1, df : 4, st : 1, sf_f : 4, sf_b : 4,
             fail_f : 4, zfail_f : 4, zpass_f : 4, fail_b : 4, zfail_b : 4, zpass_b : 4;
} nvn_ds_st;
typedef struct { uint32_t fmt : 8, offset : 19, stream : 5; } nvn_va_st;
typedef struct { uint32_t stride, divisor; } nvn_vs_st;

/* ---- the API layer's services the replay uses (runtime/nvn_native.c) ---- */
/* host pointer of a GPU address (virtual pools resolved through their page table); null when not mapped */
uint8_t *nvn_gpu_host(uint64_t gpu);
/* how many bytes from gpu on are contiguous in host memory (at most n) */
uint64_t nvn_gpu_contiguous(uint64_t gpu, uint64_t n);
/* the native CPU address of a GPU address (0: not mapped) */
uint64_t nvn_gpu_guest(uint64_t gpu);
/* the GPU address map: up to cap {gpu, cpu, size} entries into out (sorted by gpu); returns the count there is */
size_t nvn_gpu_maps_list(uint64_t (*out)[3], size_t cap);
/* the NVN GPU address of a native CPU address inside an active memory pool (0: none) */
uint64_t nvn_cpu_to_gpu(uint64_t cpu);
/* the pool holding native CPU address cpu (1 if found, setting gpu_lo, cpu_lo, size) */
int nvn_pool_range_of_cpu(uint64_t cpu, uint64_t *gpu_lo, uint64_t *cpu_lo, uint64_t *size);
/* upper limit of NVN non-virtual logical GPU addresses (512 GiB) */
uint64_t nvn_gpu_address_limit(void);
/* copies n bytes at a GPU address (page by page for virtual pools); 0 when part of it is not mapped */
int nvn_gpu_read(uint64_t gpu, void *dst, uint64_t n);
int nvn_gpu_write(uint64_t gpu, const void *src, uint64_t n);
/* the texture currently living at a storage address (the game re-initialises transient targets every frame at the
   same memory without registering them again): 1 and *out when there is one */
int nvn_tex_live_at(uint64_t gpu, nvn_tex *out);
/* a command recorded into the command buffer: the bytes the console's driver writes for it counted (the command memory
   used), and its open list for the gpu_* call (gpu_cmd_api.h; NULL: none is open) */
void *nvn_cmd_record(nvn_cmd *o, uint64_t hw_bytes);
/* the lists of n command handles called from the command buffer's open list; their bytes counted */
void nvn_cmd_call(nvn_cmd *o, int n, const uint64_t *handles);
/* NVN_DEPTH_MODE_NEAR_IS_MINUS_W (GL clip z) was selected */
int nvn_depth_minus_w(void);

/* ---- the back end's (renderer/vk_main.cpp, vk_sync.cpp) ---- */
/* fence value of everything submitted so far; waits until the GPU reached a fence (1: reached, 0: timed out) */
uint64_t rx_nvn_fence(void);
uint64_t rx_nvn_fence_q(uint64_t queue);   /* (renderer) a fence of one queue */
/* submits and presents queued so far / replayed so far (recordings released after a submit stay until it replayed) */
uint64_t rx_nvn_pushed(void);
uint64_t rx_nvn_replayed(void);
int rx_nvn_wait(uint64_t fence, uint64_t timeout_ns);
/* (the threaded web build) waits while a render target writeback not in guest memory yet will write [p, p + n): the
   game's memcpy reads the targets it copies with the CPU through this, so fences need not wait for them */
void rx_wait_writebacks_reading(const void *p, uint64_t n);
void rx_nvn_finish(void);
/* a window texture to the screen (crop: x, y, w, h; w = 0 whole) */
void rx_nvn_present(const nvn_tex *t, const int crop[4]);
/* texture / sampler descriptor registrations (copies are taken) */
void rx_nvn_register_texture(int id, const nvn_tex *t, const nvn_view *v);
void rx_nvn_register_sampler(int id, const nvn_samp_par *p);
void rx_nvn_set_texture_pool_size(int n);
/* objects that went away: what the replay made for them can go */
void rx_nvn_texture_released(const nvn_tex *t);
void rx_nvn_texture_created(const nvn_tex *t);
void rx_nvn_program_released(const nvn_prog *p);
/* a program's stages set (nvnProgramSetShaders[Ext], InitializeFromBuilder): the back end may prefetch them */
void rx_nvn_program_set(const nvn_prog *p);
/* CPU reads / writes of a texture (ReadTexels / WriteTexels) */
void rx_nvn_read_texels(const nvn_tex *t, unsigned level, unsigned layer0, const NVNcopyRegion *r, uint8_t *dst,
                        size_t row, size_t img);
void rx_nvn_write_texels(const nvn_tex *t, unsigned level, unsigned layer0, const NVNcopyRegion *r, const uint8_t *src,
                         size_t row, size_t img);
/* the CPU is about to read memory the GPU may have written: GPU results there go to guest memory now */
void rx_nvn_invalidate(uint64_t gpu, uint64_t size);
void rx_nvn_pool_created(uint64_t gpu, uint64_t size);
/* the CPU set an event's value (nvnEventSignal): in order with the submits, for the GPU's waits on it */
void rx_nvn_event_signal(uint64_t gpu, uint32_t value);
/* the memory pools (renderer/vk_memory.cpp, renderer/api/nvn_pool_role.h), not virtual ones:
   - rx_nvn_pool_create, at nvnMemoryPoolInitialize: the pool's class from its flags and role (fatal when no rule covers
     them, the message naming the pool and by, the role's patch), its Vulkan memory for the classes that have it, and
     the CPU pointer nvnMemoryPoolMap returns from then on: the storage, a mapped class's Vulkan mapping (seeded from
     the storage), or NULL (VRAM). *cls: the class;
   - rx_nvn_pool_upload: [gpu, gpu + size) of an UPLOADED pool copied from its storage before the next submission's
     work (a file read into it, the game's flush of it); ignored for the other classes;
   - rx_nvn_pool_destroy, at nvnMemoryPoolFinalize: a mapped pool's bytes copied back into its storage, its memory
     released once the GPU work that may use it completed. */
void *rx_nvn_pool_create(uint64_t gpu, void *storage, uint64_t size, uint32_t flags, int role, const char *by, int *cls);
void rx_nvn_pool_upload(uint64_t gpu, uint64_t size);
void rx_nvn_pool_destroy(uint64_t gpu, uint64_t size);

#ifdef __cplusplus
}
#endif
