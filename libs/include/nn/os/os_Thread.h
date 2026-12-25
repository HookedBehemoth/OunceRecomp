#pragma once

#include "engine/engine_Boundary.h"
#include "guest/guest_Context.h"
#include "nn/types.h"

namespace nn::os {

/// A thread the game made: the SDK's object for it, in the game's memory (the host's: guest::Thread)
struct ThreadType;

// ---- the threads of the game ----

GUEST_REPLACE_SDK() u32 CreateThread(ThreadType* pThread, void (*pFunction)(void*), void* pArgument, void* pStack, u64 stackSize, int priority);
/// The same with an ideal core (OoT's Porter thread pool)
GUEST_REPLACE_SDK()
u32 CreateThread(ThreadType* pThread, void (*pFunction)(void*), void* pArgument, void* pStack, u64 stackSize, int priority, int idealCore);
GUEST_REPLACE_SDK() void StartThread(ThreadType* pThread);
GUEST_REPLACE_SDK() void WaitThread(ThreadType* pThread);
/// Whether it has ended
GUEST_REPLACE_SDK() bool TryWaitThread(ThreadType* pThread);
GUEST_REPLACE_SDK() void DestroyThread(ThreadType* pThread);
GUEST_REPLACE_SDK() void SetThreadName(ThreadType* pThread, const char* pName);
/// The host keeps a copy, and gives that out; null: the name it was made with
GUEST_REPLACE_SDK() void SetThreadNamePointer(ThreadType* pThread, const char* pName);
GUEST_REPLACE_SDK() const char* GetThreadNamePointer(const ThreadType* pThread);
GUEST_REPLACE_SDK() ThreadType* GetCurrentThread();
GUEST_REPLACE_SDK() u64 GetThreadId(const ThreadType* pThread);
/// Lower is better
GUEST_REPLACE_SDK() int GetThreadPriority(const ThreadType* pThread);
/// The kernel's, which nothing raises here
GUEST_REPLACE_SDK() int GetThreadCurrentPriority(const ThreadType* pThread);
/// The one it had
GUEST_REPLACE_SDK() int ChangeThreadPriority(ThreadType* pThread, int priority);
/// An ideal core of -1: none, -2: the process's default core and no other, -3: the one it has. A core that the program may not
/// use, or an ideal one outside the mask, ends the program
GUEST_REPLACE_SDK() void SetThreadCoreMask(ThreadType* pThread, int idealCore, u64 affinityMask);
/// As the kernel keeps them: a thread that never set them has the core it was made with, or the default one, alone. Either may
/// be null
GUEST_REPLACE_SDK() void GetThreadCoreMask(int* pOutIdealCore, u64* pOutAffinityMask, const ThreadType* pThread);
GUEST_REPLACE_SDK() void GetCurrentStackInfo(u64* pOutAddress, u64* pOutSize);
GUEST_REPLACE_SDK() void GetThreadStackInfo(u64* pOutAddress, u64* pOutSize, const ThreadType* pThread);

// Nothing in the game calls these, and a thread of the PC's cannot be held from outside: the program ends, and says so
struct ThreadContextInfoAarch64;
GUEST_REPLACE_SDK() s32 SuspendThread(ThreadType* pThread);
GUEST_REPLACE_SDK() s32 ResumeThread(ThreadType* pThread);
GUEST_REPLACE_SDK() bool GetThreadContext(ThreadContextInfoAarch64* pOutContext, const ThreadType* pThread);
GUEST_ANSWER_SDK(0, "nothing suspends a thread") s32 GetThreadSuspendCount(const ThreadType* pThread);

// ---- the calling thread ----

GUEST_REPLACE_SDK() void YieldThread();
/// The core the calling thread is told it runs on
s32 GetCurrentCoreNumber();
/// The same, asked by the game: its asks are counted by caller (guest::Thread::AskCurrentCore)
GUEST_REPLACE_SDK(_ZN2nn2os20GetCurrentCoreNumberEv) s32 GetCurrentCoreNumberForGame(guest::ReturnAddress caller);
GUEST_REPLACE_SDK() u64 GetThreadAvailableCoreMask();
/// nn::os::SleepThread(nn::TimeSpan), asked by the game
GUEST_REPLACE_SDK(_ZN2nn2os11SleepThreadENS_8TimeSpanE) void SleepThreadForGame(s64 ns, guest::ReturnAddress caller);

// ---- thread-local storage ----

struct TlsSlot {
    u32 innerValue = 0;
};
/// 0, or os::ResultOutOfResource. The slot is 0 in every thread. The destructor (null: none) takes a thread's value when the
/// thread's function has returned, also a value of 0
GUEST_REPLACE_SDK() u32 AllocateTlsSlot(TlsSlot* pOutSlot, void (*pDestructor)(u64));
/// The same for the SDK's own use: 15 slots that AllocateTlsSlot does not give out; the program ends when they are taken
GUEST_REPLACE_SDK() u32 SdkAllocateTlsSlot(TlsSlot* pOutSlot, void (*pDestructor)(u64));
/// Of those that AllocateTlsSlot gives out
GUEST_REPLACE_SDK() s32 GetUsedTlsSlotCount();
GUEST_REPLACE_SDK() void FreeTlsSlot(TlsSlot slot);
GUEST_REPLACE_SDK() u64 GetTlsValue(TlsSlot slot);
GUEST_REPLACE_SDK() void SetTlsValue(TlsSlot slot, u64 value);

}  // namespace nn::os
