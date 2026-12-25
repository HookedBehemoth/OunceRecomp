// What is behind a memory pool, kept by its GPU address (vk_memory.cpp)
#pragma once

#include <cstdint>

#include "vk_PoolClass.h"

namespace hsd {

/// A pool begins: its class (fatal for a combination that no rule covers), and where the CPU reads and writes it: its
/// storage, a Vulkan mapping that has the storage's bytes, or null
uint8_t* memory_pool_create(uint64_t gpu, uint8_t* storage, uint64_t size, nn::gfx::NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker,
                            vk::PoolClass& cls);
/// Its end (a one-copy pool's bytes copied back into its storage first)
void memory_pool_destroy(uint64_t gpu, uint64_t size);
/// A range of an uploaded pool is copied from its storage before the next submission's work; ignored for the other classes
void memory_upload(uint64_t gpu, uint64_t size);
/// The CPU is about to read the range: nothing for memory it shares with the GPU, fatal for a pool the GPU must not write
void memory_invalidate(uint64_t gpu, uint64_t size);

}  // namespace hsd
