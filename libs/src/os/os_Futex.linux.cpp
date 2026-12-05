#include "os_Futex.h"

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

void FutexWait(std::atomic<u32>* pWord, u32 expected) {
    syscall(SYS_futex, pWord, FUTEX_WAIT_PRIVATE, expected, nullptr, nullptr, 0);
}

void FutexWaitTimeout(std::atomic<u32>* pWord, u32 expected, s64 timeoutNs) {
    struct timespec ts {
        static_cast<time_t>(timeoutNs / 1000000000LL),
        static_cast<long>(timeoutNs % 1000000000LL),
    };
    syscall(SYS_futex, pWord, FUTEX_WAIT_PRIVATE, expected, &ts, nullptr, 0);
}

void FutexWake(std::atomic<u32>* pWord, int count) {
    syscall(SYS_futex, pWord, FUTEX_WAKE_PRIVATE, count, nullptr, nullptr, 0);
}

void FutexWakeAll(std::atomic<u32>* pWord) {
    syscall(SYS_futex, pWord, FUTEX_WAKE_PRIVATE, INT_MAX, nullptr, nullptr, 0);
}

}  // namespace nn::os::detail
