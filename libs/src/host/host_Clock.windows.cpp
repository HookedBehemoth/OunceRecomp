#include "host/host_Clock.h"

#include <ctime>

#include "host_Windows.h"

#pragma comment(lib, "winmm.lib")

extern "C" __declspec(dllimport) unsigned int __stdcall timeBeginPeriod(unsigned int ms);

namespace host {

namespace {

int64_t GetFrequency() {
    static const int64_t s_Frequency = [] {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        return static_cast<int64_t>(frequency.QuadPart);
    }();
    return s_Frequency;
}

/// 1 ms scheduler ticks for the process (timed waits and Sleep end on a tick), before main
__attribute__((constructor)) void TakeShortTicks() { timeBeginPeriod(1); }

constinit thread_local HANDLE t_Timer = nullptr;

}  // namespace

int64_t CounterNs(int64_t counter) {
    const int64_t frequency = GetFrequency();
    // (split, so that the multiplication does not overflow: the counter runs at 10 MHz on current systems)
    const int64_t seconds = counter / frequency, rest = counter % frequency;
    return seconds * 1000000000LL + rest * 1000000000LL / frequency;
}

int64_t NowNs() {
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return CounterNs(counter.QuadPart);
}

// (a high-resolution waitable timer of the thread's own, so that a 100 us sleep is not a 1 ms one)
void SleepNs(int64_t ns) {
    if (ns <= 0) {
        Yield();
        return;
    }
    if (!t_Timer) t_Timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!t_Timer) t_Timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    LARGE_INTEGER due;
    due.QuadPart = -(ns + 99) / 100;   // (relative, in 100 ns)
    if (t_Timer && SetWaitableTimerEx(t_Timer, &due, 0, nullptr, nullptr, nullptr, 0)) {
        WaitForSingleObject(t_Timer, INFINITE);
        return;
    }
    Sleep(static_cast<DWORD>((ns + 999999) / 1000000));
}

void Yield() { SwitchToThread(); }

Zone GetZone(int64_t posixSeconds) {
    const __time64_t time = posixSeconds;
    tm local{};
    if (_localtime64_s(&local, &time) != 0) return {};
    const bool isSummerTime = local.tm_isdst > 0;
    return {.offset = static_cast<int32_t>(_mkgmtime64(&local) - time), .isSummerTime = isSummerTime, .name = {}};
}

}  // namespace host

/// (os_crt_windows.h's clock_gettime, for the C that calls it)
extern "C" int os_crt_clock_gettime(int /*clock*/, struct timespec* ts) {
    const int64_t ns = host::NowNs();
    ts->tv_sec = static_cast<time_t>(ns / 1000000000LL);
    ts->tv_nsec = static_cast<long>(ns % 1000000000LL);
    return 0;
}
