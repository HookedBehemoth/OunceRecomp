#pragma once

#include "nn/types.h"

namespace nn::os {

/// A thread-local storage slot of the SDK
struct TlsSlot {
    u32 innerValue = 0;
};

/// The SDK's thread operations.
void YieldThread();
s32 GetCurrentCoreNumber();
u64 GetThreadAvailableCoreMask();
u32 AllocateTlsSlot(TlsSlot* pOutSlot, void (*pDestructor)(u64));
void FreeTlsSlot(TlsSlot slot);
u64 GetTlsValue(TlsSlot slot);
void SetTlsValue(TlsSlot slot, u64 value);

}  // namespace nn::os
