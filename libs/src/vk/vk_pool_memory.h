// What is behind a memory pool, kept in the pool (vk_memory.cpp)
#pragma once

#include "nn/types.h"
#include "vk_MemoryPool.h"

namespace vk {

/// Memory for a pool that has its storage, size and flags; its class is fatal for a combination that no rule covers. It has none
/// of the storage's bytes yet
void memory_pool_create(MemoryPool& pool, const nn::gfx::PoolMaker& maker);
/// The storage's bytes go to the pool: into its mapping now, into an uploaded pool before the next submission's work
void memory_pool_fill(MemoryPool& pool);
/// Its end (where KeepsStorageBytes, the bytes copied back into its storage first). The address may be another pool's from here on
void memory_pool_destroy(MemoryPool& pool);
/// A range of an uploaded pool is copied from its storage before the next submission's work
void memory_upload(MemoryPool& pool, u64 offset, u64 size);

}  // namespace vk
