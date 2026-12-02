#pragma once

#include "nn/types.h"

namespace nn::os {

/// A thread-local storage slot of the SDK
struct TlsSlot {
    u32 innerValue = 0;
};

/// The SDK's thread operations (not ported).
void YieldThread();
s32 GetCurrentCoreNumber();
u64 GetTlsValue(TlsSlot slot);

}  // namespace nn::os
