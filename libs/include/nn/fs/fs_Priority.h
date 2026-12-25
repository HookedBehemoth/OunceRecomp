#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::fs {

/// A thread's file access priority (the SDK's)
enum Priority : s32 {
    Priority_Realtime = 0,
    Priority_Normal = 1,
    Priority_Low = 2,
};

/// The calling thread's file access priority
GUEST_REPLACE_SDK() void SetPriorityOnCurrentThread(Priority priority);

}  // namespace nn::fs
