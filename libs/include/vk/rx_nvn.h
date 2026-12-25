/* What is left in C of the renderer's side of NVN: the GPU addresses and the pools as C calls them.

   Addresses: a GPU address is a guest address for ordinary memory pools (identity map). A virtual pool (NVN sparse
   memory) gets GPU addresses above 4 GB, which no guest pointer can reach, and a page table (64 KiB pages) to the
   physical pools' guest addresses; nvn_gpu_* resolve both. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "nvn_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* a memory pool (vk_MemoryPool.h, where C++ has it), for the runtime's C */
/* a file is read into [address, address + size): before it (done 0), and after it (vk::BeginFileRead, EndFileRead) */
void nvn_pool_file_read(uint64_t address, uint64_t size, int done);

/* ---- the GPU addresses, for the runtime's C (vk_address_map.h, where C++ has them) ---- */
typedef struct { uint64_t gpu, cpu, size; bool is_mapped; } nvn_address_range;   /* (vk::AddressRange) */
uint8_t *nvn_gpu_host(uint64_t gpu);
uint64_t nvn_cpu_to_gpu(uint64_t cpu);
size_t nvn_gpu_maps_list(nvn_address_range *out, size_t cap);
size_t nvn_gpu_mapped_list(nvn_address_range *out, size_t cap);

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
