#pragma once

#include "nn/types.h"

// The NVN entry points the translated code calls: the same ones the game calls. The game's executable fills the table
// (each entry the renderer's function of that name), before the first translated step runs

namespace nvn {

struct Procs {
    void (*CommandBufferCallCommands)(void* pCmd, s32 count, const u64* pHandles) = nullptr;
};

const Procs& GetProcs();
void SetProcs(const Procs& procs);

}  // namespace nvn
