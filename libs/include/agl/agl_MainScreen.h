#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_RenderTarget.h"
#include "nn/types.h"

namespace agl {

struct TextureSamplerData;

/// Changes the colors of the finished picture: for a color vision that is weak or missing, or to gray
struct ColorVisionFilter {
    static constexpr u32 Type_Gray = 3;   // 0 to 2: the kinds of color vision
    static constexpr u32 Strength_Half = 1;
    static constexpr u32 Method_OneMatrixEach = 0;   // (with a matrix for each strength)
    static constexpr u32 Method_OneMatrix = 1;
    static constexpr u32 Method_TwoMatrices = 2;     // the pixel's side of a plane chooses

    u8 isOn = 0;         // +0x00: 1
    u8 reserved01[3] = {};
    u32 type = 0;        // +0x04: Type_*
    s32 strength = 0;    // +0x08: Strength_* (the name is a guess)
    u32 method = 0;      // +0x0c: Method_*
    s32 unk10 = 0;

    /// Over the buffer's first color target (f_836d0130). The picture is read from the same target
    void Draw(DrawHolder& holder, RenderBuffer& buffer) const;
};
static_assert(NN_OFFSETOF(ColorVisionFilter, type) == 0x4);
static_assert(NN_OFFSETOF(ColorVisionFilter, method) == 0xc);
static_assert(NN_OFFSETOF(ColorVisionFilter, unk10) == 0x10);

/// Draws the frame on the main thread: the layers' lists, and what comes over them (its first part)
struct MainScreen {
    /// Where the finished picture's way to the window is kept
    struct WindowOwner {
        u8 reserved000[0x1a0] = {};
        const void* pBlit = nullptr;   // +0x1a0: an agl::WindowBlit, null: none
    };
    struct Framework {
        u8 reserved00[0x20] = {};
        void* pOwner = nullptr;   // +0x20
    };
    struct Pause {
        static constexpr u32 Flag_NoBlit = 1u << 0;

        u8 reserved00[0xc] = {};
        u32 flags = 0;   // +0x0c: Flag_*
    };

    u8 reserved000[0xa8] = {};
    const Framework* pFramework = nullptr;       // +0x0a8
    u8 reserved0b0[0xd8 - 0xb0] = {};
    const Pause* pPause = nullptr;               // +0x0d8 (the name is a guess)
    u8 reserved0e0[0xac8 - 0xe0] = {};
    const ColorVisionFilter* pColorVision = nullptr;   // +0xac8

    /// The buffer it was drawn into, null when the frame is not drawn (pass_draw_main_screen)
    GUEST_REPLACE(pass_draw_main_screen) RenderBuffer* Draw(DrawHolder& holder) const;
};
static_assert(NN_OFFSETOF(MainScreen::WindowOwner, pBlit) == 0x1a0);
static_assert(NN_OFFSETOF(MainScreen::Framework, pOwner) == 0x20);
static_assert(NN_OFFSETOF(MainScreen, pFramework) == 0xa8);
static_assert(NN_OFFSETOF(MainScreen, pPause) == 0xd8);
static_assert(NN_OFFSETOF(MainScreen, pColorVision) == 0xac8);

}  // namespace agl
