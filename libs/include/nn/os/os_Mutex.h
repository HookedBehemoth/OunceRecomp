#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::os {

/// The SDK's mutex object (engine layout; its fields are the SDK's).
struct alignas(4) MutexType {
    u8 storage[0x20] = {};
};
static_assert(sizeof(MutexType) == 0x20);

GUEST_REPLACE_SDK() void InitializeMutex(MutexType* pMutex, bool isRecursive, s32 lockLevel);
GUEST_REPLACE_SDK() void FinalizeMutex(MutexType* pMutex);
GUEST_REPLACE_SDK() void LockMutex(MutexType* pMutex);
GUEST_REPLACE_SDK() bool TryLockMutex(MutexType* pMutex);
GUEST_REPLACE_SDK() void UnlockMutex(MutexType* pMutex);
GUEST_REPLACE_SDK() bool IsMutexLockedByCurrentThread(const MutexType* pMutex);

}  // namespace nn::os
