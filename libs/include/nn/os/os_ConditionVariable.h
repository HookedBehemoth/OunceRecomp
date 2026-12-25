#pragma once

#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

namespace nn::os {

struct alignas(4) ConditionVariableType {
    u8 storage[0x8] = {};
};
static_assert(sizeof(ConditionVariableType) == 0x8);

enum ConditionVariableStatus {
    ConditionVariableStatus_Timeout = 0,
    ConditionVariableStatus_NoTimeout = 1,
};

GUEST_REPLACE_SDK() void InitializeConditionVariable(ConditionVariableType* pCond);
GUEST_REPLACE_SDK() void FinalizeConditionVariable(ConditionVariableType* pCond);
GUEST_REPLACE_SDK() void SignalConditionVariable(ConditionVariableType* pCond);
GUEST_REPLACE_SDK() void BroadcastConditionVariable(ConditionVariableType* pCond);
GUEST_REPLACE_SDK() void WaitConditionVariable(ConditionVariableType* pCond, MutexType* pMutex);
GUEST_REPLACE_SDK(_ZN2nn2os26TimedWaitConditionVariableEPNS0_21ConditionVariableTypeEPNS0_9MutexTypeENS_8TimeSpanE)
ConditionVariableStatus TimedWaitConditionVariable(ConditionVariableType* pCond, MutexType* pMutex, s64 timeout);

}  // namespace nn::os
