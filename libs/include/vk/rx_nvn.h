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
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "nvn_api.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NVN_MAGIC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

/* ---- objects (in place in the game's NVN object memory; each fits the reserved size of its type) ---- */
#define NVN_FITS(T, H) _Static_assert(sizeof(T) <= sizeof(H), #T " is larger than " #H)

typedef struct { uint32_t flags; } nvn_dev_builder;
typedef struct { uint32_t magic, flags, origin, depth_mode; } nvn_dev;

/* a memory pool (vk_MemoryPool.h, where C++ has it), for the runtime's C */
/* a file is read into [address, address + size): before it (done 0), and after it (vk::BeginFileRead, EndFileRead) */
void nvn_pool_file_read(uint64_t address, uint64_t size, int done);

/* ---- the GPU addresses, for the runtime's C (vk_address_map.h, where C++ has them) ---- */
typedef struct { uint64_t gpu, cpu, size; bool is_mapped; } nvn_address_range;   /* (vk::AddressRange) */
uint8_t *nvn_gpu_host(uint64_t gpu);
uint64_t nvn_cpu_to_gpu(uint64_t cpu);
size_t nvn_gpu_maps_list(nvn_address_range *out, size_t cap);
size_t nvn_gpu_mapped_list(nvn_address_range *out, size_t cap);

/* ---- the API layer's services the replay uses (runtime/nvn_native.c) ---- */
/* NVN_DEPTH_MODE_NEAR_IS_MINUS_W (GL clip z) was selected */
int nvn_depth_minus_w(void);
/* (runtime/texwatch.c, debug.texwatch) a texture is made or ended: CPU writes into its storage are watched between them.
   maker: a string that stays */
typedef struct texwatch_texture {
    uint64_t serial, gpu, size;           /* the storage's GPU address and bytes */
    uint32_t width, height, depth, levels, format, target, flags;
    uint32_t stride;                      /* of rows; 0: block-linear */
} texwatch_texture;
void texwatch_created(const texwatch_texture *t, const char *maker);
void texwatch_released(const texwatch_texture *t);

/* ---- the back end's (libs/src/vk/vk_main.cpp, vk_sync.cpp) ---- */
/* (the threaded web build) waits while a render target writeback not in guest memory yet will write [p, p + n): the
   game's memcpy reads the targets it copies with the CPU through this, so fences need not wait for them */
void rx_wait_writebacks_reading(const void *p, uint64_t n);
#ifdef __cplusplus
}
#endif
