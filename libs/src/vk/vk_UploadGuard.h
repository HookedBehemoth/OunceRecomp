// The storage of uploaded pools, read-only while they live. The GPU has its own copy of such a pool, taken when it is made and
// then only where a file is read into the storage or the game flushes a range. Any other write of the CPU's would reach the
// storage alone: it faults and stops the game, naming the pool and the writer.
#pragma once

#include "nn/types.h"

namespace vk {

/// The storage of one pool; its strings live as long as the process
struct UploadedStorage {
    u8* pStorage;
    u64 size;
    u64 gpuAddress;
    u32 flags;
    const char* pRole;
    const char* pMaker;
};
void GuardStorage(const UploadedStorage& storage);
/// The storage of the pool that begins there is writable again
void ReleaseStorage(u64 gpuAddress);
/// Whether a file is being read into the bytes
bool IsFileReadInto(const u8* pMemory, u64 size);
/// The CPU has written the bytes with their pages opened (a one-copy pool's end): their part of the uploaded pools goes to the
/// GPU, and those pools' pages are read-only again
void EndStorageWrite(const u8* pMemory, u64 size);

}  // namespace vk
