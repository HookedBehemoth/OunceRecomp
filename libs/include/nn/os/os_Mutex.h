#pragma once

#include "nn/types.h"

namespace nn::os {

/// The SDK's mutex object (engine layout; its fields are the SDK's).
struct alignas(4) MutexType {
    u8 storage[0x20] = {};
};
static_assert(sizeof(MutexType) == 0x20);

/// The SDK's mutex operations (not ported).
void InitializeMutex(MutexType* pMutex, bool isRecursive, s32 lockLevel);
void FinalizeMutex(MutexType* pMutex);
void LockMutex(MutexType* pMutex);
bool TryLockMutex(MutexType* pMutex);
void UnlockMutex(MutexType* pMutex);
bool IsMutexLockedByCurrentThread(const MutexType* pMutex);

}  // namespace nn::os
