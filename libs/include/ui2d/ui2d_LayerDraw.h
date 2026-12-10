#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "ui2d/ui2d_Constants.h"
#include "ui2d/ui2d_Layout.h"
#include "ui2d/ui2d_Resources.h"
#include "ui2d/ui2d_View.h"

namespace ui2d {

/// What the drawing needs of the whole system
struct DrawResources {
    GraphicsResource graphics;                // +0x0000
    u8 reserved0a98[0x388] = {};
    ConstantMemory constants;                 // +0x0e20
};
static_assert(NN_OFFSETOF(DrawResources, constants) == 0xe20);
static_assert(NN_OFFSETOF(DrawResources, constants.frame) == 0x1048);

struct CanvasSystem {
    u8 reserved00[0xe8] = {};
    DrawResources* pResources = nullptr;   // +0xe8
    u8 reservedf0[0x14] = {};
    f32 values[2] = {};                    // +0x104: for the constants
};
static_assert(NN_OFFSETOF(CanvasSystem, values) == 0x104);

struct Canvas {
    u8 reserved000[0x20] = {};
    CanvasSystem* pSystem = nullptr;   // +0x020
    u8 reserved028[0x190] = {};
    View view;                         // +0x1b8
};
static_assert(NN_OFFSETOF(Canvas, view) == 0x1b8);

/// A layout as a layer's drawer has it
struct DrawnLayout {
    struct Owner {
        u8 reserved00[0x40] = {};
        Layout* pLayout = nullptr;   // +0x40
    };

    Owner* pOwner = nullptr;
    u8 reserved08[0x10] = {};
    void* pUnk18 = nullptr;   // +0x18: goes to the constants
};

/// What a layer's item is drawn with
struct ItemDrawInfo {
    struct Targets {
        agl::RenderBuffer* pBuffer = nullptr;
        void* pUnk08 = nullptr;
        const agl::Viewport* pViewport = nullptr;   // +0x10
        void* pUnk18 = nullptr;
        agl::DrawHolder* pHolder = nullptr;         // +0x20
    };

    const Targets* pTargets = nullptr;
};

/// Draws one layout in a 2D layer
struct LayoutLayerDrawer {
    u8 reserved00[0x28] = {};
    const Canvas* pCanvas = nullptr;       // +0x28
    u8 reserved30[0x38] = {};
    const DrawnLayout* pLayout = nullptr;  // +0x68

    /// (f_802f3ae0)
    GUEST_REPLACE(ui_layout_draw) void Draw(const ItemDrawInfo& info, nn::gfx::CommandBuffer& commands) const;
};
static_assert(NN_OFFSETOF(LayoutLayerDrawer, pLayout) == 0x68);

}  // namespace ui2d
