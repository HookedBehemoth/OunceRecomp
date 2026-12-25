#pragma once

// The renderer's command functions (libs/include/vk/gpu_cmd_api.h) as the unit tests link them: each call is kept with its
// arguments, so a test reads what a CommandBuffer asked of the renderer

#include <cstring>

#include "nn/types.h"
#include "vk/vk_Buffer.h"
#include "vk/vk_MemoryPool.h"

namespace nn::test::gpu {

struct Call {
    static constexpr s32 MaxArgs = 10;
    const char* pName;       // the function's: "BindProgram"; without gpu_ of the lists' and queues': "list_begin"
    const void* pList;       // the open list it was recorded into
    u64 args[MaxArgs];       // after the list: an integer sign-extended, a pointer's address, a float's bits
    f32 Float(s32 i) const {
        f32 value;
        std::memcpy(&value, &args[i], sizeof(value));
        return value;
    }
};

/// A buffer over memory of the test's
struct BufferOver {
    vk::MemoryPool pool = {};
    vk::Buffer buffer = {};

    template <typename T>
    void SetUp(T* pMemory, u64 size) {
        pool.Initialize(reinterpret_cast<u8*>(pMemory), size, nn::gfx::NvnMemoryPoolFlags::CpuCached, {});
        buffer.Initialize(&pool, 0, size);
    }
};

/// Forgets every call
void Reset();
/// How many textures were registered since the start (Reset keeps it)
s32 GetTextureRegistrations();
/// How many programs are there now
s32 GetProgramCount();
s32 Count(const char* pName);
/// The last call of the name; one with a null name if there is none
const Call& Last(const char* pName);

}  // namespace nn::test::gpu
