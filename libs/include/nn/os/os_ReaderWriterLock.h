#pragma once

#include "nn/types.h"

namespace nn::os {

/// The SDK's reader-writer lock object (engine layout; its fields are the SDK's).
struct alignas(4) ReaderWriterLockType {
    u8 storage[0x30] = {};
};

/// The SDK's reader-writer lock operations (not ported).
void InitializeReaderWriterLock(ReaderWriterLockType* pLock);
void FinalizeReaderWriterLock(ReaderWriterLockType* pLock);
bool IsWriteLockHeldByCurrentThread(const ReaderWriterLockType* pLock);
void AcquireReadLock(ReaderWriterLockType* pLock);
void ReleaseReadLock(ReaderWriterLockType* pLock);
void AcquireWriteLock(ReaderWriterLockType* pLock);
bool TryAcquireWriteLock(ReaderWriterLockType* pLock);
void ReleaseWriteLock(ReaderWriterLockType* pLock);

}  // namespace nn::os
