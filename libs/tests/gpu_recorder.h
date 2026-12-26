#pragma once

// The renderer's command functions (libs/include/vk/vk_Commands.h) as the unit tests link them: each call is kept with its
// arguments, so a test reads what a CommandBuffer asked of the renderer

#include <cstring>

#include "nn/gfx/gfx_CommandList.h"
#include "nn/types.h"
#include "vk/vk_Buffer.h"
#include "vk/vk_MemoryPool.h"
#include "vk/vk_Queue.h"
#include "vk/vk_Texture.h"
#include "vk/vk_TextureView.h"

/// The renderer's list and queue here: how many hold the list, how many submissions the queue had (its fence too)
struct nn::gfx::NativeCommandList {
    s32 holders = 0;
};
struct nn::gfx::NativeQueue {
    u64 submissions = 0;
};

namespace nn::test::gpu {

struct Call {
    static constexpr s32 MaxArgs = 10;
    const char* pName;       // the function's: "BindProgram"; the lists' and queues' as "list_begin"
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
/// What the next copy of a texture into a buffer leaves there once the GPU is waited for (vk::Finish), not before
void SetTexelsToCopy(const void* pTexels, u64 size);
/// What vk::Texture told the renderer, since the start (Reset keeps it)
struct TextureCounts {
    s32 made = 0, ended = 0;
    const vk::Image* pEndedImage = nullptr;   // the last ended one's
};
const TextureCounts& GetTextureCounts();
/// The last vk::PrepareProgram, since the start: its attributes' formats by location
struct PreparedProgram {
    s32 count = 0;   // of all calls
    const void* pProgram = nullptr;
    u8 formats[16] = {};
};
const PreparedProgram& GetPreparedProgram();
/// The maker of the last texture made
const char* GetTextureMaker();
/// What an id was registered with last: the renderer reads the texture then, and copies the view
struct Descriptor {
    u64 serial = 0;
    u64 address = 0;
    bool hasView = false;
    vk::TextureView view = {};
};
/// (an id below 64)
const Descriptor& GetDescriptor(s32 id);
/// How many textures were registered since the start (Reset keeps it)
s32 GetTextureRegistrations();
/// How many programs are there now
s32 GetProgramCount();
s32 Count(const char* pName);
/// The last call of the name; one with a null name if there is none
const Call& Last(const char* pName);

}  // namespace nn::test::gpu
