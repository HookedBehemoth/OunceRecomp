#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_Buffer.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"

namespace agl {
struct DrawHolder;
struct DynamicTexture;
}  // namespace agl

namespace game {

/// The movie player's renderer (0x1c0 bytes; the NDVE one, 0x2f0, begins with it): two copies of the decoded frame's NV12
/// planes in GPU memory, which movie_frame_queue_pop writes, and the frame's draw
struct GUEST_CLASS(vt_movie_renderer) MovieRenderer {
    static constexpr s32 CopyCount = 2;

    void* pVtable = nullptr;                          // +0x000
    nn::os::MutexType mutex;                          // +0x008
    u8 reserved028[4] = {};
    u32 width = 0;                                    // +0x02c: the frame's
    u32 height = 0;                                   // +0x030
    f32 value = 0.0f;                                 // +0x034: the player's, kept # ?
    agl::GPUMemBlockBase memory[CopyCount];           // +0x038: a copy's planes, luma then chroma
    u32 copy = 0;                                     // +0x0b8: the copy of the last frame
    u8 reserved0bc[0x14] = {};
    nn::gfx::NativeBuffer lumaBuffers[CopyCount];     // +0x0d0: NVN buffers on each copy's memory
    nn::gfx::NativeBuffer chromaBuffers[CopyCount];   // +0x130
    u32 unk190 = 0;                                   // +0x190
    u8 reserved194[0x1c] = {};
    void* pOwner = nullptr;                           // +0x1b0 # ?
    u8 reserved1b8[8] = {};

    MovieRenderer() = delete;

    /// The planes' memory and buffers for frames of the size
    GUEST_REPLACE(movie_renderer_init) void Init(f32 newValue, void* pHeap, void* pNewOwner, u32 newWidth, u32 newHeight);
    /// The buffers and the memory given back (the NDVE renderer's release too)
    GUEST_REPLACE(movie_renderer_finalize) void Finalize();
    /// The destructor's body
    GUEST_REPLACE(movie_renderer_destruct) void Destruct();
    /// The last frame's planes into two textures of the frame, which the renderer's draw takes
    GUEST_REPLACE(movie_renderer_copy_frame) void CopyFrame(agl::DrawHolder& holder, u32 param0, u32 param1);
    /// The frame drawn from the plane textures (movie_renderer_draw_plain, or the NDVE one)
    GUEST_VIRTUAL(0x18) void Draw(agl::DrawHolder& holder, agl::DynamicTexture* pLuma, agl::DynamicTexture* pChroma,
                                  u32 param0, u32 param1);

private:
    const nn::gfx::NativeBuffer& GetBuffer(const nn::gfx::NativeBuffer (&buffers)[CopyCount]) const {
        return buffers[copy < static_cast<u32>(CopyCount) ? copy : 0];
    }
};
static_assert(NN_OFFSETOF(MovieRenderer, width) == 0x2c);
static_assert(NN_OFFSETOF(MovieRenderer, memory) == 0x38);
static_assert(NN_OFFSETOF(MovieRenderer, copy) == 0xb8);
static_assert(NN_OFFSETOF(MovieRenderer, lumaBuffers) == 0xd0);
static_assert(NN_OFFSETOF(MovieRenderer, chromaBuffers) == 0x130);
static_assert(NN_OFFSETOF(MovieRenderer, unk190) == 0x190);
static_assert(NN_OFFSETOF(MovieRenderer, pOwner) == 0x1b0);
static_assert(sizeof(MovieRenderer) == 0x1c0);

}  // namespace game
