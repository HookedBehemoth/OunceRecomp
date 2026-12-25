#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::os {

struct alignas(8) SemaphoreType {
    u8 storage[0x28] = {};
};
static_assert(sizeof(SemaphoreType) == 0x28);

struct alignas(4) LightSemaphoreType {
    u8 storage[0x18] = {};
};
static_assert(sizeof(LightSemaphoreType) == 0x18);

GUEST_REPLACE_SDK() void InitializeSemaphore(SemaphoreType* pSema, s32 initialCount, s32 maxCount);
GUEST_REPLACE_SDK() void FinalizeSemaphore(SemaphoreType* pSema);
GUEST_REPLACE_SDK() void AcquireSemaphore(SemaphoreType* pSema);
GUEST_REPLACE_SDK() bool TryAcquireSemaphore(SemaphoreType* pSema);
GUEST_REPLACE_SDK() void ReleaseSemaphore(SemaphoreType* pSema);
GUEST_REPLACE_SDK() void ReleaseSemaphore(SemaphoreType* pSema, s32 count);

GUEST_REPLACE_SDK() void InitializeLightSemaphore(LightSemaphoreType* pSema, s32 initialCount, s32 maxCount);
GUEST_REPLACE_SDK() void FinalizeLightSemaphore(LightSemaphoreType* pSema);
GUEST_REPLACE_SDK() void AcquireLightSemaphore(LightSemaphoreType* pSema);
GUEST_REPLACE_SDK() void ReleaseLightSemaphore(LightSemaphoreType* pSema);
GUEST_REPLACE_SDK() void ReleaseLightSemaphore(LightSemaphoreType* pSema, s32 count);

}  // namespace nn::os
