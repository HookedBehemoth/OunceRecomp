#pragma once

#include "agl/agl_DrawRecord.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace agl {

/// The window's texture and where on it the picture goes
struct BlitWindow {
    static constexpr u32 Format_Rgba8 = 0x25;     // NVN's
    static constexpr u32 Format_Rgba16f = 0x29;
    static constexpr u32 Format_Rgb10a2 = 0x3d;   // (a guess)
    static constexpr u32 TextureCount = 3;

    u8 reserved00[0x08] = {};
    f32 width = 0.0f;                             // +0x08
    f32 height = 0.0f;                            // +0x0c
    u8 isDrawn = 0;                               // +0x10
    u8 reserved11[0x18 - 0x11] = {};
    s32 formatCount = 0;                          // +0x18
    u8 reserved1c[4] = {};
    const u32* const* ppFormats = nullptr;        // +0x20
    u8 reserved28[0x68 - 0x28] = {};
    u32 format = 0;                               // +0x68
    u8 reserved6c[4] = {};
    void* pNvnWindow = nullptr;                   // +0x70
    void* pAcquireSync = nullptr;                 // +0x78: NVNsync*
    u32 texture = 0;                              // +0x80: this frame's
    u32 lastPresentedTexture = 0;                 // +0x84
    void* pTextures[TextureCount] = {};           // +0x88: NVNtexture*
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
    void* pMemoryPool = nullptr;                  // +0xc0: NVNmemoryPool*
    u8 formatDirty = 0;                           // +0xc8

    const void* const* GetTexture() const { return &pTextures[texture < TextureCount ? texture : 0u]; }
    /// Made in its memory: its class, the format list with RGBA8, no textures, interval 1 (blit_window_construct)
    GUEST_CALL(blit_window_construct) void Construct();
    /// The format added to the list unless it is there (blit_window_add_format)
    GUEST_CALL(blit_window_add_format) void AddFormat(u32 nvnFormat);
    /// The textures: 3 when the bit 0 is set, else 2, all active (f_80f69950)
    void SetTextureCount(u8 tripleBuffer) { numActiveTextures = numTextures = (tripleBuffer & 1) != 0 ? 3 : 2; }
    GUEST_REPLACE(window_interval) void SetPresentInterval(u8 interval);
    GUEST_REPLACE(window_active_textures) void SetNumActiveTextures(u8 count);
    void AcquireTexture(u32& waitIndex, u32& recordIndex, u32 ringCount);
    void ApplyCropIfDirty();
    GUEST_REPLACE(window_recreate) void RecreateIfDirty();
    /// The window's textures, their pool, its sync and the NVN window (display_buffers_pool_init): the pool of the
    /// largest texture of the formats times the textures, each texture an object of the heap in it, the first texture
    /// acquired; the crop the whole texture
    GUEST_REPLACE(display_buffers_pool_init) void InitBuffers(void* pHeap);
};
static_assert(NN_OFFSETOF(BlitWindow, width) == 0x08);
static_assert(NN_OFFSETOF(BlitWindow, formatCount) == 0x18);
static_assert(NN_OFFSETOF(BlitWindow, ppFormats) == 0x20);
static_assert(NN_OFFSETOF(BlitWindow, format) == 0x68);
static_assert(NN_OFFSETOF(BlitWindow, pNvnWindow) == 0x70);
static_assert(NN_OFFSETOF(BlitWindow, pAcquireSync) == 0x78);
static_assert(NN_OFFSETOF(BlitWindow, texture) == 0x80);
static_assert(NN_OFFSETOF(BlitWindow, pTextures) == 0x88);
static_assert(NN_OFFSETOF(BlitWindow, pNativeWindow) == 0xa0);
static_assert(NN_OFFSETOF(BlitWindow, presentInterval) == 0xa8);
static_assert(NN_OFFSETOF(BlitWindow, cropDirty) == 0xab);
static_assert(NN_OFFSETOF(BlitWindow, x0) == 0xac);
static_assert(NN_OFFSETOF(BlitWindow, pMemoryPool) == 0xc0);
static_assert(NN_OFFSETOF(BlitWindow, formatDirty) == 0xc8);

/// Copies the finished picture to the window (its first part)
struct WindowBlit {
    static constexpr u8 Mode_Mask = 3;
    static constexpr u8 Mode_SrgbView = 1;
    static constexpr u8 Mode_Convert = 3;

    u8 reserved00[0x20] = {};
    RenderTargetColor* pSource = nullptr;   // +0x20
    u8 reserved28[0x68 - 0x28] = {};
    static constexpr u8 Mode_Wide = 1u << 2;   // the picture's colors are not taken to another gamut (a guess)

    u8 mode = 0;                            // +0x68: Mode_*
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
    static constexpr u32 Clear_Color = 1u << 0;
    static constexpr u32 Clear_Depth = 1u << 1;
    static constexpr u32 Clear_Stencil = 1u << 2;

    const void* pVirtuals = nullptr;
    f32 virtualSize[2] = {};               // +0x08
    f32 physicalArea[4] = {};              // +0x10: x0, y0, x1, y1
    const void* pColorTexture = nullptr;   // +0x20: NVNtexture*
    const void* pDepthTexture = nullptr;   // +0x28: NVNtexture*

    /// Pushed on the holder ("sead"), its textures the targets (its slot +0x20)
    GUEST_REPLACE(window_frame_buffer_bind) void Bind(DrawHolder& holder);
    /// Its picture (its physical area's size) copied, filtered, onto the window's texture of this frame at the window's
    /// size; the window drawn (its slot +0x30)
    GUEST_REPLACE(window_frame_buffer_copy) void CopyToWindow(DrawHolder& holder, BlitWindow& window) const;
    /// The bound targets cleared as the flags (Clear_*) say: the colour in every channel, the depth, the stencil (its
    /// slot +0x38)
    GUEST_REPLACE(window_frame_buffer_clear) void Clear(DrawHolder& holder, u32 flags, const f32* pColor, f32 depth, s32 stencil);
};
static_assert(NN_OFFSETOF(WindowFrameBuffer, physicalArea) == 0x10);
static_assert(sizeof(WindowFrameBuffer) == 0x30);

/// The window's frame buffer made on the heap: its colour (RGBA8) and depth textures of the size in one pool, each
/// registered in the device's texture pool; its virtual size the given one's, its area the size
/// (sead_framework_graphics_init's when the window draws through it; its frame's +0x110)
GUEST_REPLACE(window_frame_buffer_create) WindowFrameBuffer* CreateWindowFrameBuffer(void* pHeap, const f32* pVirtualSize,
                                                                                   u32 width, u32 height);
static_assert(NN_OFFSETOF(WindowFrameBuffer, pDepthTexture) == 0x28);

}  // namespace agl
