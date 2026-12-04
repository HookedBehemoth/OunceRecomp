#pragma once

#include <atomic>

#include "nn/types.h"

// Waiting for a value another thread writes, and waking who waits for it, with the game's own functions: threads of both
// sides wait for the same values

namespace engine {

/// Returns when the value is no longer the one seen, or earlier
void WaitForChange(std::atomic_ref<u64> value, u64& place, u64 seen);

/// Wakes the threads that wait for the value to change
void WakeWaiters(std::atomic_ref<u64> value, u64& place);

}  // namespace engine
