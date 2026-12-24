#pragma once

// The renderer's command functions (renderer/api/gpu_cmd_api.h) as the unit tests link them: each call is kept with its
// arguments, so a test reads what a CommandBuffer asked of the renderer

#include <cstring>

#include "nn/types.h"

namespace nn::test::gpu {

struct Call {
    static constexpr s32 MaxArgs = 10;
    const char* pName;       // without gpu_: "bind_program"; "call_commands" for the lists called
    const void* pCommands;   // the NVN command buffer it was recorded into
    u64 args[MaxArgs];       // after the list: an integer sign-extended, a pointer's address, a float's bits
    f32 Float(s32 i) const {
        f32 value;
        std::memcpy(&value, &args[i], sizeof(value));
        return value;
    }
};

/// Forgets every call and byte
void Reset();
s32 Count(const char* pName);
/// The last call of the name; one with a null name if there is none
const Call& Last(const char* pName);
/// The bytes counted for the console's command memory
u64 CommandBytes();

}  // namespace nn::test::gpu
