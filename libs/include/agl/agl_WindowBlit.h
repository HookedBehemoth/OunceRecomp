#pragma once

#include "agl/agl_DrawRecord.h"
#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Framework.h"

namespace nn::gfx {
class Window;
}
namespace sead {
class Heap;
}

namespace agl {

/// The window's texture and where on it the picture goes
struct BlitWindow {
    static constexpr u32 TextureCount = 3;

    u8 reserved00[0x08] = {};
    f32 width = 0.0f;                             // +0x08
    f32 height = 0.0f;                            // +0x0c
    u8 isDrawn = 0;                               // +0x10
    u8 reserved11[0x18 - 0x11] = {};
    s32 formatCount = 0;                          // +0x18
    u8 reserved1c[4] = {};
    const nn::gfx::NvnFormat* const* ppFormats = nullptr;   // +0x20: the formats the window may take
    u8 reserved28[0x68 - 0x28] = {};
    nn::gfx::NvnFormat format = nn::gfx::NvnFormat::None;   // +0x68: RGBA8, or HDR10's RGB10A2 / scRGB's RGBA16F
    u8 reserved6c[4] = {};
    nn::gfx::Window* pTurns = nullptr;            // +0x70: the turns its textures take
    u8 reserved78[8] = {};
    u32 texture = 0;                              // +0x80: this frame's
    u32 lastPresentedTexture = 0;                 // +0x84
    vk::Texture* pTextures[TextureCount] = {};   // +0x88
    void* pNativeWindow = nullptr;                // +0xa0
    u8 presentInterval = 0;                       // +0xa8
    u8 numActiveTextures = 0;                     // +0xa9
    u8 numTextures = 0;                           // +0xaa
    u8 cropDirty = 0;                             // +0xab
    s32 x0 = 0;                                   // +0xac
    s32 y0 = 0;
    s32 x1 = 0;
    s32 y1 = 0;
    u8 reservedbc[4] = {};
    vk::MemoryPool* pMemoryPool = nullptr;   // +0xc0
    u8 formatDirty = 0;                           // +0xc8

    const vk::Texture* const* GetTexture() const { return &pTextures[texture < TextureCount ? texture : 0u]; }
    /// Made in its memory: its class, the format list with RGBA8, no textures, interval 1 (blit_window_construct)
    GUEST_CALL(blit_window_construct) void Construct();
    /// The format added to the list unless it is there (blit_window_add_format)
    GUEST_CALL(blit_window_add_format) void AddFormat(nn::gfx::NvnFormat nvnFormat);
    /// The textures: 3 when the bit 0 is set, else 2, all active (f_80f69950)
    void SetTextureCount(u8 tripleBuffer) { numActiveTextures = numTextures = (tripleBuffer & 1) != 0 ? 3 : 2; }
    GUEST_REPLACE(window_interval) void SetPresentInterval(u8 interval);
    GUEST_REPLACE(window_active_textures) void SetNumActiveTextures(u8 count);
    void AcquireTexture(u32& waitIndex, u32& recordIndex, u32 ringCount);
    void ApplyCropIfDirty();
    GUEST_REPLACE(window_recreate) void RecreateIfDirty();
    /// The window's textures, their pool and their turns (display_buffers_pool_init): the pool of the
    /// largest texture of the formats times the textures, each texture an object of the heap in it, the first texture
    /// acquired; the crop the whole texture
    GUEST_REPLACE(display_buffers_pool_init) void InitBuffers(sead::Heap* pHeap);
};
static_assert(NN_OFFSETOF(BlitWindow, width) == 0x08);
static_assert(NN_OFFSETOF(BlitWindow, formatCount) == 0x18);
static_assert(NN_OFFSETOF(BlitWindow, ppFormats) == 0x20);
static_assert(NN_OFFSETOF(BlitWindow, format) == 0x68);
static_assert(NN_OFFSETOF(BlitWindow, pTurns) == 0x70);
static_assert(NN_OFFSETOF(BlitWindow, texture) == 0x80);
static_assert(NN_OFFSETOF(BlitWindow, pTextures) == 0x88);
static_assert(NN_OFFSETOF(BlitWindow, pNativeWindow) == 0xa0);
static_assert(NN_OFFSETOF(BlitWindow, presentInterval) == 0xa8);
static_assert(NN_OFFSETOF(BlitWindow, cropDirty) == 0xab);
static_assert(NN_OFFSETOF(BlitWindow, x0) == 0xac);
static_assert(NN_OFFSETOF(BlitWindow, pMemoryPool) == 0xc0);
static_assert(NN_OFFSETOF(BlitWindow, formatDirty) == 0xc8);

/// How the window blit takes the picture to the window (WindowBlit::mode): its conversion in the low two bits
enum class WindowBlitMode : u8 {
    None = 0,
    SrgbView = 1,      // the window's RGBA8 texture is written through an sRGB view
    Convert = 3,       // the picture is converted by the sRGB gamma program
    Conversion = 3,    // (the bits of the conversion)
    Wide = 1u << 2,    // the picture's colors are not taken to another gamut (a guess)
};
NN_UTIL_ENUM_FLAGS(WindowBlitMode)

/// Copies the finished picture to the window (its first part)
struct WindowBlit {
    /// The mode's conversion
    WindowBlitMode GetConversion() const { return mode & WindowBlitMode::Conversion; }

    u8 reserved00[0x08] = {};
    f32 virtualSize[2] = {};                // +0x08: the source's
    f32 physicalArea[4] = {};               // +0x10
    RenderTargetColor* pSource = nullptr;   // +0x20
    u8 reserved28[0x68 - 0x28] = {};
    WindowBlitMode mode = WindowBlitMode::None;   // +0x68
    u8 isFlipped = 0;                       // +0x69: 1
    u16 brightness = 0;                     // +0x6a: in nits (a guess)
    u8 debugKind = 0;                       // +0x6c: not 0: another program draws

    /// (pass_final_blit)
    GUEST_REPLACE(pass_final_blit) void Draw(DrawHolder& holder, BlitWindow& window) const;
};
static_assert(NN_OFFSETOF(WindowBlit, pSource) == 0x20);
static_assert(NN_OFFSETOF(WindowBlit, mode) == 0x68);
static_assert(NN_OFFSETOF(WindowBlit, brightness) == 0x6a);
static_assert(NN_OFFSETOF(WindowBlit, debugKind) == 0x6c);

/// What the window blit's debug program is told: its lines over the picture, for an HDR or a plain target
struct DebugBlit {
    bool isOn = false;                            // +0x00: nothing drawn when not
    u8 isHdr = 0;                                 // +0x01
    u8 isPlain = 0;                               // +0x02
    u8 reserved03 = 0;
    u16 lineCount = 0;                            // +0x04: 0 counts as one
};
static_assert(NN_OFFSETOF(DebugBlit, isHdr) == 0x01);
static_assert(NN_OFFSETOF(DebugBlit, isPlain) == 0x02);
static_assert(NN_OFFSETOF(DebugBlit, lineCount) == 0x04);
/// The scaled draw programs' debug program over the bound targets, one triangle
GUEST_REPLACE(blit_debug) void DrawDebugBlit(DrawHolder& holder, const DebugBlit& blit);

/// sead's frame buffer of the window (vt_window_frame_buffer; the frame's +0x110): its own NVN textures in place of a
/// render buffer's targets
struct WindowFrameBuffer {
    const void* pVirtuals = nullptr;
    f32 virtualSize[2] = {};               // +0x08
    f32 physicalArea[4] = {};              // +0x10: x0, y0, x1, y1
    const vk::Texture* pColorTexture = nullptr;   // +0x20
    const vk::Texture* pDepthTexture = nullptr;   // +0x28

    /// Pushed on the holder ("sead"), its textures the targets (its slot +0x20)
    GUEST_REPLACE(window_frame_buffer_bind) void Bind(DrawHolder& holder);
    /// Its picture (its physical area's size) copied, filtered, onto the window's texture of this frame at the window's
    /// size; the window drawn (its slot +0x30)
    GUEST_REPLACE(window_frame_buffer_copy) void CopyToWindow(DrawHolder& holder, BlitWindow& window) const;
    /// The bound targets cleared as the flags say: the colour in every channel, the depth, the stencil (its slot +0x38)
    GUEST_REPLACE(window_frame_buffer_clear) void Clear(DrawHolder& holder, sead::FrameBufferClear flags, const f32* pColor,
                                                        f32 depth, s32 stencil);
};
static_assert(NN_OFFSETOF(WindowFrameBuffer, physicalArea) == 0x10);
static_assert(sizeof(WindowFrameBuffer) == 0x30);

/// The window's frame buffer made on the heap: its colour (RGBA8) and depth textures of the size in one pool, each
/// registered in the device's texture pool; its virtual size the given one's, its area the size
/// (sead_framework_graphics_init's when the window draws through it; its frame's +0x110)
GUEST_REPLACE(window_frame_buffer_create) WindowFrameBuffer* CreateWindowFrameBuffer(sead::Heap* pHeap, const f32* pVirtualSize,
                                                                                   u32 width, u32 height);
static_assert(NN_OFFSETOF(WindowFrameBuffer, pDepthTexture) == 0x28);

}  // namespace agl
