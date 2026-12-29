#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::os {

/// A fiber the game made: the SDK's object for it, in the game's memory (the host's: guest::Fiber)
struct FiberType;

GUEST_REPLACE_SDK()
void InitializeFiber(FiberType* pFiber, FiberType* (*pFunction)(void*), void* pArgument, void* pStack, u64 stackSize, int flags);
GUEST_REPLACE_SDK() void FinalizeFiber(FiberType* pFiber);
/// Null: the thread runs its own context
GUEST_REPLACE_SDK() FiberType* GetCurrentFiber();
/// Null goes back to the thread's own context
GUEST_REPLACE_SDK() void SwitchToFiber(FiberType* pFiber);

}  // namespace nn::os
