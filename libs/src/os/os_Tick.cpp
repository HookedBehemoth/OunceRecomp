#include "nn/os/os_Tick.h"

#include <cerrno>
#include <ctime>

namespace nn::os {

namespace {

constexpr s64 kTickFrequencyHz = 31250000;
constexpr s64 kNsPerSecond = 1000000000;

}  // namespace

Tick GetSystemTick() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<s64>(ts.tv_sec) * kTickFrequencyHz +
           (static_cast<s64>(ts.tv_nsec) * kTickFrequencyHz) / kNsPerSecond;
}

s64 ConvertToTimeSpan(Tick tick) { return (tick * kNsPerSecond) / kTickFrequencyHz; }

s64 GetSystemTickFrequency() { return kTickFrequencyHz; }

void SleepThread(s64 timeSpan) {
    if (timeSpan <= 0) return;
    struct timespec req {
        static_cast<time_t>(timeSpan / kNsPerSecond), static_cast<long>(timeSpan % kNsPerSecond)
    };
    while (clock_nanosleep(CLOCK_MONOTONIC, 0, &req, &req) == EINTR) {}
}

}  // namespace nn::os
