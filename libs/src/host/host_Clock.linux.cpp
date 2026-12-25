#include "host/host_Clock.h"

#include <cerrno>
#include <cstdio>
#include <ctime>
#include <sched.h>
#include <sys/prctl.h>

namespace host {

namespace {

/// The kernel's timer slack (50 us by default) is added to every sleep's and every timed wait's end: the game's short
/// sleeps (a 100 us poll) would take half again as long. It is a thread's own, and a new thread inherits it: set for the
/// main thread here, before anything starts one
__attribute__((constructor)) void RemoveTimerSlack() { prctl(PR_SET_TIMERSLACK, 1UL, 0, 0, 0); }

}  // namespace

int64_t NowNs() {
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<int64_t>(now.tv_sec) * 1000000000LL + now.tv_nsec;
}

void SleepNs(int64_t ns) {
    if (ns <= 0) {
        sched_yield();
        return;
    }
    // (relative: a deadline read here could be past at the call, which would then keep the core)
    timespec left{static_cast<time_t>(ns / 1000000000LL), static_cast<long>(ns % 1000000000LL)};
    while (clock_nanosleep(CLOCK_MONOTONIC, 0, &left, &left) == EINTR) {}
}

void Yield() { sched_yield(); }

Zone GetZone(int64_t posixSeconds) {
    const time_t time = posixSeconds;
    tm local{};
    if (!localtime_r(&time, &local)) return {};
    Zone zone{.offset = static_cast<int32_t>(local.tm_gmtoff), .isSummerTime = local.tm_isdst > 0, .name = {}};
    if (local.tm_zone) std::snprintf(zone.name, sizeof(zone.name), "%s", local.tm_zone);
    return zone;
}

}  // namespace host
