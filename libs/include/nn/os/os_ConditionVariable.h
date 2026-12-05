#pragma once

#include "nn/os/os_Mutex.h"
#include "nn/types.h"

namespace nn::os {

struct alignas(4) ConditionVariableType {
    u8 storage[0x8] = {};
};
static_assert(sizeof(ConditionVariableType) == 0x8);

void InitializeConditionVariable(ConditionVariableType* pCond);
void FinalizeConditionVariable(ConditionVariableType* pCond);
void SignalConditionVariable(ConditionVariableType* pCond);
void BroadcastConditionVariable(ConditionVariableType* pCond);
void WaitConditionVariable(ConditionVariableType* pCond, MutexType* pMutex);

}  // namespace nn::os
