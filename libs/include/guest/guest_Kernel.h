#pragma once

#include <cstdint>

#include "engine/engine_Boundary.h"
#include "guest/guest_Thread.h"

/// The kernel's waits, for the SDK's user-mode locks: Horizon's mutex arbitration, process-wide condition variables and
/// address arbiter. The words live in the guest's memory and lifted code changes them without the kernel.
namespace guest {

/// A Horizon result; 0 is success
enum class KernelResult : uint32_t {
    Success = 0,
    OutOfMemory = 0xCA01,
    InvalidCoreId = 0xE201,
    InvalidHandle = 0xE401,
    InvalidCombination = 0xE801,
    TimedOut = 0xEA01,
    InvalidEnum = 0xF001,
    InvalidState = 0xFA01,
};

/// A mutex word: the holder's handle, bit 30 "has waiters". A thread that loses the race for it sets bit 30 and calls
/// ArbitrateLock; the holder's ArbitrateUnlock hands the word straight to the best waiter (the lowest priority value, then
/// the one that has waited longest). A wait on a condition variable releases the mutex and sleeps on the key; a signal
/// moves a waiter to its mutex, or gives it the mutex when that is free (switchbrew "SVC", libnx mutex.c and condvar.c)
GUEST_SVC(0x1A) KernelResult ArbitrateLock(ThreadHandle holder, uint32_t* pMutex, ThreadHandle self);
GUEST_SVC(0x1B) KernelResult ArbitrateUnlock(uint32_t* pMutex);
GUEST_SVC(0x1C) KernelResult WaitProcessWideKey(uint32_t* pMutex, uint32_t* pKey, ThreadHandle self, int64_t timeoutNs);
/// 0 or less: every waiter
GUEST_SVC(0x1D) void SignalProcessWideKey(uint32_t* pKey, int32_t count);

enum class ArbitrationType : uint32_t { WaitIfLessThan, DecrementAndWaitIfLessThan, WaitIfEqual, WaitIfEqual64 };
enum class SignalType : uint32_t { Signal, SignalAndIncrementIfEqual, SignalAndModifyByWaitingCountIfEqual };
/// The look at the value and the sleep are one step against a signal, as in Horizon's KAddressArbiter
GUEST_SVC(0x34) KernelResult WaitForAddress(void* pAddress, ArbitrationType type, int64_t value, int64_t timeoutNs);
GUEST_SVC(0x35) KernelResult SignalToAddress(uint32_t* pAddress, SignalType type, int32_t value, int32_t count);

/// To the log: every thread that waits in one of these, with the words it waits on, then every thread's handle
void LogKernelWaiters();

}  // namespace guest
