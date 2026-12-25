// The storage of uploaded pools, read-only while they live. The GPU has its own copy of such a pool, taken when it is made and
// then only where a file is read into the storage. Any other write of the CPU's would reach the
// storage alone: it faults and stops the game, naming the pool and the writer.
// The storage of a pool with one copy holds nothing while the pool lives: a file read into it stops the game too.
#pragma once

#include "nn/types.h"

namespace vk {

/// The storage of one pool; its strings live as long as the process
struct PoolStorage {
    u8* pStorage;
    u64 size;
    u64 gpuAddress;
    u32 flags;
    const char* pRole;
    const char* pMaker;
};
void GuardStorage(const PoolStorage& storage);
/// The storage of the pool that begins there is writable again
void ReleaseStorage(u64 gpuAddress);
/// No file may be read into the storage from here on (one being read now is fatal, as one that begins later is)
void SealStorage(const PoolStorage& storage);
/// The storage of the pool that begins there holds its bytes again
void UnsealStorage(u64 gpuAddress);
/// The CPU has written the bytes with their pages opened (a one-copy pool's end): their part of the uploaded pools goes to the
/// GPU, and those pools' pages are read-only again
void EndStorageWrite(const u8* pMemory, u64 size);

}  // namespace vk
