#pragma once

#include <atomic>

#include "nn/types.h"

namespace nn::os::detail {

inline void CpuPause() {
#if defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    __asm__ __volatile__("yield");
#endif
}

u32 SelfTid();
s64 NowNs();
void SleepNs(s64 ns);
void FutexWait(std::atomic<u32>* pWord, u32 expected);
void FutexWaitTimeout(std::atomic<u32>* pWord, u32 expected, s64 timeoutNs);
bool FutexWaitUntil(std::atomic<u32>* pWord, u32 expected, s64 deadlineNs);
void FutexWake(std::atomic<u32>* pWord, int count);
void FutexWakeAll(std::atomic<u32>* pWord);

inline void LockWordSlow(std::atomic<u32>* state) {
    u32 expected = 0;
    for (int i = 0; i < 100; ++i) {
        if (state->load(std::memory_order_relaxed) == 0) {
            expected = 0;
            if (state->compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
                return;
            }
        }
        CpuPause();
    }

    expected = state->exchange(2, std::memory_order_acquire);
    while (expected != 0) {
        FutexWait(state, 2);
        expected = state->exchange(2, std::memory_order_acquire);
    }
}

inline void LockWord(std::atomic<u32>* state) {
    u32 expected = 0;
    if (!state->compare_exchange_strong(expected, 1, std::memory_order_acquire, std::memory_order_relaxed)) {
        LockWordSlow(state);
    }
}

inline void UnlockWord(std::atomic<u32>* state) {
    if (state->fetch_sub(1, std::memory_order_release) != 1) {
        state->store(0, std::memory_order_release);
        FutexWake(state, 1);
    }
}

}  // namespace nn::os::detail
