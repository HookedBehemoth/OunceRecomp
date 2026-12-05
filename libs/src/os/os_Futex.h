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
void FutexWaitBitset(std::atomic<u32>* pWord, u32 expected, u32 bitset);
void FutexWake(std::atomic<u32>* pWord, int count);
void FutexWakeAll(std::atomic<u32>* pWord);
void FutexWakeBitset(std::atomic<u32>* pWord, int count, u32 bitset);

}  // namespace nn::os::detail
