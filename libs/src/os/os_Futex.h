#pragma once

#include "host/host_Clock.h"
#include "host/host_Futex.h"
#include "host/host_Thread.h"
#include "nn/types.h"

/// The wait under nn::os' objects, which have the SDK's layouts: host's, as its own locks take it
namespace nn::os::detail {

using host::CpuPause;
using host::FutexWait;
using host::FutexWaitTimeout;
using host::FutexWaitUntil;
using host::FutexWake;
using host::FutexWakeAll;
using host::LockWord;
using host::NowNs;
using host::UnlockWord;

inline u32 SelfTid() { return host::CurrentThreadId(); }
inline void SleepNs(s64 ns) {
    if (ns > 0) host::SleepNs(ns);
}

}  // namespace nn::os::detail
