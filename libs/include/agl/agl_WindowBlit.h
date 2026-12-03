#pragma once

#include "agl/agl_DrawRecord.h"
#include "nn/types.h"

namespace agl {

/// The window's texture and where on it the picture goes (its first part)
struct BlitWindow {
    static constexpr u32 Format_Rgba8 = 0x25;     // NVN's
    static constexpr u32 Format_Rgba16f = 0x29;
    static constexpr u32 Format_Rgb10a2 = 0x3d;   // (a guess)
    static constexpr u32 TextureCount = 3;

    u8 reserved00[0x10] = {};
    u8 isDrawn = 0;                               // +0x10
    u8 reserved11[0x68 - 0x11] = {};
    u32 format = 0;                               // +0x68
    u8 reserved6c[0x80 - 0x6c] = {};
    u32 texture = 0;                              // +0x80: this frame's
    u8 reserved84[4] = {};
    const void* pTextures[TextureCount] = {};     // +0x88: NVN textures
    u8 reserveda0[0xac - 0xa0] = {};
    s32 x0 = 0;                                   // +0xac
    s32 y0 = 0;
    s32 x1 = 0;
    s32 y1 = 0;

    const void* const* GetTexture() const { return &pTextures[texture < TextureCount ? texture : 0u]; }
};
static_assert(NN_OFFSETOF(BlitWindow, format) == 0x68);
static_assert(NN_OFFSETOF(BlitWindow, texture) == 0x80);
static_assert(NN_OFFSETOF(BlitWindow, x0) == 0xac);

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
    void Draw(DrawHolder& holder, BlitWindow& window) const;
};
static_assert(NN_OFFSETOF(WindowBlit, pSource) == 0x20);
static_assert(NN_OFFSETOF(WindowBlit, mode) == 0x68);
static_assert(NN_OFFSETOF(WindowBlit, brightness) == 0x6a);
static_assert(NN_OFFSETOF(WindowBlit, debugKind) == 0x6c);

}  // namespace agl
