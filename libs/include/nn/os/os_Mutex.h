#pragma once

#include "nn/types.h"

namespace nn::os {

/// The SDK's mutex object (engine layout; its fields are the SDK's).
struct MutexType {
    u8 storage[0x20] = {};
};
static_assert(sizeof(MutexType) == 0x20);

/// The SDK's mutex operations (not ported).
void LockMutex(MutexType* pMutex);
void UnlockMutex(MutexType* pMutex);

/// The SDK's lock of many readers or one writer, and its reading side (not ported).
struct ReaderWriterLockType {
    u8 storage[0x30] = {};
};
void AcquireReadLock(ReaderWriterLockType* pLock);
void ReleaseReadLock(ReaderWriterLockType* pLock);

}  // namespace nn::os
