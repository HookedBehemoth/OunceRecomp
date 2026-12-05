#include "os_Futex.h"

#include <cerrno>
#include <climits>
#include <ctime>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace nn::os::detail {

u32 SelfTid() {
    thread_local u32 s_tid = 0;
    if (s_tid == 0) s_tid = static_cast<u32>(syscall(SYS_gettid));
    return s_tid;
}

s64 NowNs() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<s64>(ts.tv_sec) * 1000000000LL + static_cast<s64>(ts.tv_nsec);
}

void SleepNs(s64 ns) {
    if (ns <= 0) return;
    struct timespec req {
        static_cast<time_t>(ns / 1000000000LL),
        static_cast<long>(ns % 1000000000LL),
    };
    while (clock_nanosleep(CLOCK_MONOTONIC, 0, &req, &req) == EINTR) {}
}

void FutexWait(std::atomic<u32>* pWord, u32 expected) {
    syscall(SYS_futex, pWord, FUTEX_WAIT_PRIVATE, expected, nullptr, nullptr, 0);
}

void FutexWaitTimeout(std::atomic<u32>* pWord, u32 expected, s64 timeoutNs) {
    if (timeoutNs <= 0) return;
    struct timespec ts {
        static_cast<time_t>(timeoutNs / 1000000000LL),
        static_cast<long>(timeoutNs % 1000000000LL),
    };
    syscall(SYS_futex, pWord, FUTEX_WAIT_PRIVATE, expected, &ts, nullptr, 0);
}

bool FutexWaitUntil(std::atomic<u32>* pWord, u32 expected, s64 deadlineNs) {
    struct timespec ts {};
    if (deadlineNs >= 0) {
        ts.tv_sec = static_cast<time_t>(deadlineNs / 1000000000LL);
        ts.tv_nsec = static_cast<long>(deadlineNs % 1000000000LL);
    }
    const long r = syscall(SYS_futex, pWord, FUTEX_WAIT_BITSET_PRIVATE, expected,
                           deadlineNs >= 0 ? &ts : nullptr, nullptr, FUTEX_BITSET_MATCH_ANY);
    return !(r == -1 && errno == ETIMEDOUT);
}

void FutexWaitBitset(std::atomic<u32>* pWord, u32 expected, u32 bitset) {
    syscall(SYS_futex, pWord, FUTEX_WAIT_BITSET_PRIVATE, expected, nullptr, nullptr, bitset);
}

void FutexWake(std::atomic<u32>* pWord, int count) {
    syscall(SYS_futex, pWord, FUTEX_WAKE_PRIVATE, count, nullptr, nullptr, 0);
}

void FutexWakeAll(std::atomic<u32>* pWord) {
    syscall(SYS_futex, pWord, FUTEX_WAKE_PRIVATE, INT_MAX, nullptr, nullptr, 0);
}

void FutexWakeBitset(std::atomic<u32>* pWord, int count, u32 bitset) {
    syscall(SYS_futex, pWord, FUTEX_WAKE_BITSET_PRIVATE, count, nullptr, nullptr, bitset);
}

}  // namespace nn::os::detail
