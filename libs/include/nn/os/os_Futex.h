#pragma once

#include <atomic>

#include "nn/types.h"

namespace nn::os {

/// Returns when the value is no longer the one seen, or earlier.
void WaitForChange(std::atomic_ref<u64> value, u64& place, u64 seen);

/// Wakes threads waiting for the value at place to change.
void WakeWaiters(u64& place);

}  // namespace nn::os
