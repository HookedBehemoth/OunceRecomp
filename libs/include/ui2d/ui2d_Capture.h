#pragma once

#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"
#include "ui2d/ui2d_DrawState.h"

namespace ui2d {

class Layout;
struct RenderTargetInfo;

/// A texture panes are drawn into
struct CaptureTexture {
    static constexpr u8 Frame_Every = 1;   // drawn again in every frame

    struct TextureMemory {
        nn::gfx::Texture texture;
        u8 reserved10[0xc8] = {};
    };

    u8 reserved000[0x10] = {};
    nn::gfx::DescriptorSlot slot;       // +0x010
    TextureMemory texture;              // +0x018
    u8 textureView[0x48] = {};          // +0x0f0
    ColorView colorView;                // +0x138
    u8 reserved150[0x30] = {};
    agl::TextureData* pDynamicTexture = nullptr;   // +0x180: the texture, when it has none of its own
    Viewport viewport;                  // +0x188
    Scissor scissor;                    // +0x1b8
    s32 width = 0;                      // +0x1d8
    s32 height = 0;                     // +0x1dc
    s32 isAllocated = 0;                // +0x1e0
    u8 frame = 0xff;                    // +0x1e4
    u8 format = 0;                      // +0x1e5
    u8 hasOwnTexture = 0;               // +0x1e6: `texture`, seen through colorView
    u8 reserved1e7 = 0;

    /// A dynamic texture is given back
    void Free();
    /// Clears it; it is the target, with its viewport and scissor
    void Clear(DrawState& state, Framebuffer& framebuffer, const f32 color[4]) const;
    void SetTarget(DrawState& state, Framebuffer& framebuffer) const;
    void ClearAndSetTarget(DrawState& state, Framebuffer& framebuffer, const f32 color[4]) const;
    /// What is behind the rectangle of the frame copied into the texture
    void CopyFrom(DrawState& state, const RenderTargetInfo& target, const Rect& rect, bool isYDown) const;
};
static_assert(sizeof(CaptureTexture) == 0x1e8);
static_assert(NN_OFFSETOF(CaptureTexture, textureView) == 0xf0);
static_assert(NN_OFFSETOF(CaptureTexture, pDynamicTexture) == 0x180);
static_assert(NN_OFFSETOF(CaptureTexture, viewport) == 0x188);
static_assert(NN_OFFSETOF(CaptureTexture, hasOwnTexture) == 0x1e6);

/// Copies all of a texture to all of another, at the pixels' size
void CopyCapture(DrawState& state, const CaptureTexture& to, const CaptureTexture& from);

/// The target the layouts are drawn into, as the copies from it need it
struct RenderTargetInfo {
    const NvnTextureObject* pNvnTexture = nullptr;
    s32 width = 0;
    s32 height = 0;
    Rect area;   // the pixels of the target that are the layouts'; all 0: all
};

/// What a capture pane shows: the panes under it, drawn into a texture
struct CapturePicture {
    static constexpr u16 Flag_DrawNow = 1u << 3;    // it is drawn in this frame
    static constexpr u16 Flag_HasFilter = 1u << 4;  // a second texture, made from the one drawn into, is shown
    static constexpr u16 UseMask = 3;
    static constexpr u16 Use_EveryFrame = 2;

    u8 reserved000[0x10] = {};
    Pane* pPane = nullptr;                // +0x010
    CaptureTexture drawn;                 // +0x018: what is drawn into
    CaptureTexture* pFiltered = nullptr;  // +0x200
    View view;                            // +0x208
    f32 clearColor[4] = {};               // +0x2b8
    u8 reserved2c8[4] = {};
    u16 flags = 0;                        // +0x2cc
    u16 reserved2ce = 0;
    f32 scale = 0.0f;                     // +0x2d0: pixels for a unit of the layout

    /// Whether it is drawn now; once for each time it is asked for
    bool TakeDraw() {
        if ((flags & Flag_DrawNow) == 0) return false;
        flags = static_cast<u16>(flags & ~Flag_DrawNow);
        return true;
    }
    bool HasFilter() const { return (flags & Flag_HasFilter) != 0; }
    bool IsUsedEveryFrame() const { return (flags & UseMask) == Use_EveryFrame; }
    /// The second texture made
    void Filter(DrawState& state, agl::DrawHolder& holder, agl::RenderBuffer& buffer, const Pane& pane);
    void FreeTextures();
};
static_assert(NN_OFFSETOF(CapturePicture, drawn) == 0x18);
static_assert(NN_OFFSETOF(CapturePicture, view) == 0x208);
static_assert(NN_OFFSETOF(CapturePicture, clearColor) == 0x2b8);
static_assert(NN_OFFSETOF(CapturePicture, flags) == 0x2cc);

}  // namespace ui2d
