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

/// Waits at most the time span (ns; 0 or less: only looks); whether it got one
GUEST_REPLACE_SDK(_ZN2nn2os21TimedAcquireSemaphoreEPNS0_13SemaphoreTypeENS_8TimeSpanE) bool TimedAcquireSemaphore(SemaphoreType* pSema, s64 timeout);
GUEST_REPLACE_SDK() s32 GetCurrentSemaphoreCount(const SemaphoreType* pSema);

GUEST_REPLACE_SDK() void InitializeLightSemaphore(LightSemaphoreType* pSema, s32 initialCount, s32 maxCount);
GUEST_REPLACE_SDK() void FinalizeLightSemaphore(LightSemaphoreType* pSema);
GUEST_REPLACE_SDK() void AcquireLightSemaphore(LightSemaphoreType* pSema);
GUEST_REPLACE_SDK() bool TryAcquireLightSemaphore(LightSemaphoreType* pSema);
GUEST_REPLACE_SDK(_ZN2nn2os26TimedAcquireLightSemaphoreEPNS0_18LightSemaphoreTypeENS_8TimeSpanE)
bool TimedAcquireLightSemaphore(LightSemaphoreType* pSema, s64 timeout);
GUEST_REPLACE_SDK() s32 GetCurrentLightSemaphoreCount(const LightSemaphoreType* pSema);
GUEST_REPLACE_SDK() void ReleaseLightSemaphore(LightSemaphoreType* pSema);
GUEST_REPLACE_SDK() void ReleaseLightSemaphore(LightSemaphoreType* pSema, s32 count);

}  // namespace nn::os
