#include "nn/os/os_Tick.h"

#include <cerrno>
#include <cstdint>
#include <ctime>

extern "C" uint64_t hos_ticks(void);   // (runtime/hos.h; the libs tests' own: tests/engine_stubs.cpp)

namespace nn::os {

namespace {

constexpr s64 kTickFrequencyHz = 31250000;   // (runtime/hos.h's HOS_TICK_HZ)
constexpr s64 kNsPerSecond = 1000000000;

}  // namespace

/// The game's count (the program's: libs/src/guest/hos_process.c, from its first tick), the one the game's GetSystemTick
/// returns: libs and the game keep ticks in the same objects and subtract one's from the other's
Tick GetSystemTick() {
    return static_cast<Tick>(hos_ticks());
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
