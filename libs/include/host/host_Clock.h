#pragma once

#include <cstdint>

namespace host {

/// A wait without end: any negative timeout
inline constexpr int64_t kForever = -1;

/// The monotonic clock
int64_t NowNs();
/// At least `ns` from the call, to within the kernel's wake-up latency: no rounding to milliseconds. 0 or less: a Yield
void SleepNs(int64_t ns);
/// Gives the core to another ready thread, if there is one
void Yield();

}  // namespace host
