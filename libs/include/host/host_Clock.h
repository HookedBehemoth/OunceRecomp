#pragma once

#include <cstdint>

namespace host {

/// A wait without end: any negative timeout
inline constexpr int64_t kForever = -1;

/// The monotonic clock
int64_t NowNs();
#ifdef _WIN32
/// A value of Windows' performance counter, NowNs's clock, as NowNs gives it
int64_t CounterNs(int64_t counter);
#endif
/// At least `ns` from the call, to within the kernel's wake-up latency: no rounding to milliseconds. 0 or less: a Yield
void SleepNs(int64_t ns);
/// Gives the core to another ready thread, if there is one
void Yield();

/// The PC's time zone at a moment, in POSIX seconds
struct Zone {
    int32_t offset;   ///< seconds east of UTC
    bool isSummerTime;
    char name[8];   ///< "CET"; "" when the system has no short one
};
Zone GetZone(int64_t posixSeconds);

}  // namespace host
