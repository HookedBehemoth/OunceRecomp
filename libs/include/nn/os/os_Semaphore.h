#pragma once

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

void InitializeSemaphore(SemaphoreType* pSema, s32 initialCount, s32 maxCount);
void FinalizeSemaphore(SemaphoreType* pSema);
void AcquireSemaphore(SemaphoreType* pSema);
void ReleaseSemaphore(SemaphoreType* pSema, s32 count);

void InitializeLightSemaphore(LightSemaphoreType* pSema, s32 initialCount, s32 maxCount);
void FinalizeLightSemaphore(LightSemaphoreType* pSema);
void AcquireLightSemaphore(LightSemaphoreType* pSema);
void ReleaseLightSemaphore(LightSemaphoreType* pSema);
void ReleaseLightSemaphore(LightSemaphoreType* pSema, s32 count);

}  // namespace nn::os
