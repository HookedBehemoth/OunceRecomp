#pragma once

#include <atomic>
#include <limits>

#include "host/host_Clock.h"
#include "host/host_Futex.h"
#include "host/host_Thread.h"
#include "nn/types.h"
#include "ounce/ounce_LoadHold.h"

/// The wait under nn::os' objects, which have the SDK's layouts: host's, as its own locks take it
namespace nn::os::detail {

using host::CpuPause;
using host::FutexWake;
using host::FutexWakeAll;
using host::LockWord;
using host::NowNs;
using host::UnlockWord;

template <typename... Arguments>
void FutexWait(Arguments... arguments) {
    host::FutexWait(arguments...);
    ounce::OnThreadWoken();
}
template <typename... Arguments>
void FutexWaitUntil(Arguments... arguments) {
    host::FutexWaitUntil(arguments...);
    ounce::OnThreadWoken();
}

/// A deadline that does not come
constexpr s64 kNever = std::numeric_limits<s64>::max();

constexpr s64 SaturatedAdd(s64 a, s64 b) {
    s64 sum;
    return __builtin_add_overflow(a, b, &sum) ? kNever : sum;
}
/// The time a wait ends that begins now: a negative timeout never, and one beyond the clock's end neither, as the SDK's
inline s64 GetDeadline(s64 timeoutNs) { return timeoutNs < 0 ? kNever : SaturatedAdd(NowNs(), timeoutNs); }
/// Sleeps on the word until it changes or the deadline comes
inline void FutexSleep(std::atomic<u32>* pWord, u32 expected, s64 deadline) {
    if (deadline == kNever) FutexWait(pWord, expected);
    else FutexWaitUntil(pWord, expected, deadline);
}
constexpr s64 AtLeastZero(s64 timeoutNs) { return timeoutNs > 0 ? timeoutNs : 0; }

inline u32 SelfTid() { return host::CurrentThreadId(); }
inline void SleepNs(s64 ns) {
    if (ns > 0) host::SleepNs(ns);
}

}  // namespace nn::os::detail
