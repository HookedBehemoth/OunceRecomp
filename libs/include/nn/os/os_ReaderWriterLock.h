#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::os {

struct ThreadType;

/// The SDK's reader-writer lock object (engine layout; its fields are the SDK's).
struct alignas(4) ReaderWriterLockType {
    u8 storage[0x30] = {};
};
static_assert(sizeof(ReaderWriterLockType) == 0x30);

GUEST_REPLACE_SDK() void InitializeReaderWriterLock(ReaderWriterLockType* pLock);
GUEST_REPLACE_SDK() void FinalizeReaderWriterLock(ReaderWriterLockType* pLock);
GUEST_REPLACE_SDK() bool IsWriteLockHeldByCurrentThread(const ReaderWriterLockType* pLock);
/// By any thread
GUEST_REPLACE_SDK() bool IsReadLockHeld(const ReaderWriterLockType* pLock);
GUEST_REPLACE_SDK() bool IsReaderWriterLockOwnerThread(const ReaderWriterLockType* pLock);
/// The thread that holds it for writing: 0, or kResultNotOwned
GUEST_REPLACE_SDK() u32 GetReaderWriterLockOwnerThread(ThreadType** ppOutThread, const ReaderWriterLockType* pLock);
GUEST_REPLACE_SDK() void AcquireReadLock(ReaderWriterLockType* pLock);
GUEST_REPLACE_SDK() bool TryAcquireReadLock(ReaderWriterLockType* pLock);
GUEST_REPLACE_SDK() void ReleaseReadLock(ReaderWriterLockType* pLock);
GUEST_REPLACE_SDK() void AcquireWriteLock(ReaderWriterLockType* pLock);
GUEST_REPLACE_SDK() bool TryAcquireWriteLock(ReaderWriterLockType* pLock);
GUEST_REPLACE_SDK() void ReleaseWriteLock(ReaderWriterLockType* pLock);

}  // namespace nn::os
