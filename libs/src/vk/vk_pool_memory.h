// What is behind a memory pool, kept by its GPU address (vk_memory.cpp)
#pragma once

#include <cstdint>

#include "vk_PoolClass.h"

namespace vk {

struct PoolMemory {
    uint64_t address = 0;                         // its buffer's device address; a number for a host-only pool (TakeStorageNumbers)
    PoolClass cls = PoolClass::Invalid;
    uint8_t* cpu = nullptr;                       // where the CPU reads and writes it: its storage, a Vulkan mapping, or null
};
/// Memory for a pool, whose class is fatal for a combination that no rule covers. It has none of the storage's bytes yet
PoolMemory memory_pool_create(uint8_t* storage, uint64_t size, nn::gfx::NvnMemoryPoolFlags flags, const nn::gfx::PoolMaker& maker);
/// The storage's bytes go to the pool: into its mapping now, into an uploaded pool before the next submission's work
void memory_pool_fill(uint64_t gpu);
/// Its end (a one-copy pool's bytes copied back into its storage first). The address may be another pool's from here on
void memory_pool_destroy(uint64_t gpu, uint64_t size);
/// A range of an uploaded pool is copied from its storage before the next submission's work; ignored for the other classes
void memory_upload(uint64_t gpu, uint64_t size);

}  // namespace vk
