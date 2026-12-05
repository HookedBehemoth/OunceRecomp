#pragma once

#include <atomic>

#include "nn/types.h"

namespace nn::os::detail {

u32 SelfTid();
s64 NowNs();
void SleepNs(s64 ns);
void FutexWait(std::atomic<u32>* pWord, u32 expected);
void FutexWaitTimeout(std::atomic<u32>* pWord, u32 expected, s64 timeoutNs);
void FutexWake(std::atomic<u32>* pWord, int count);
void FutexWakeAll(std::atomic<u32>* pWord);

}  // namespace nn::os::detail
