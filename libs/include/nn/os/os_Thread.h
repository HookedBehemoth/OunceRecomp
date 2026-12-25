#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::os {

/// A thread the game made (its SDK object, the runtime's)
struct ThreadType;
/// That thread's ideal core (-1: kept) and the cores it may run on (the import's stub: libs/src/guest/hos_thread.c)
GUEST_CALL(sys_os_set_thread_core_mask) void SetThreadCoreMask(ThreadType* pThread, s32 idealCore, u64 affinityMask);
/// That thread's id (the import's stub)
GUEST_CALL(sys_os_get_thread_id) u64 GetThreadIdOfGame(const ThreadType* pThread);
/// A thread-local storage slot of the SDK
struct TlsSlot {
    u32 innerValue = 0;
};

/// The SDK's thread operations.
void YieldThread();
s32 GetCurrentCoreNumber();
u64 GetThreadAvailableCoreMask();
u32 AllocateTlsSlot(TlsSlot* pOutSlot, void (*pDestructor)(u64));
void FreeTlsSlot(TlsSlot slot);
u64 GetTlsValue(TlsSlot slot);
void SetTlsValue(TlsSlot slot, u64 value);

}  // namespace nn::os
