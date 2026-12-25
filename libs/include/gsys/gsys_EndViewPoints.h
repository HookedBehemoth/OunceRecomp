#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

/// One request's point (the rest U)
struct EndViewPoint {
    u8 reserved00[0xc] = {};
    nn::util::Float3 values = {};   // +0x0c: the first three words of the point's block
    u8 reserved18[0x35 - 0x18] = {};
    u8 elements[1] = {};            // +0x35: the storage block's element, by the view's elementIndex
};

/// EndViewPointView::flags
enum class EndViewPointViewFlag : u8 {
    None = 0,
    Texture0 = 1u << 0,             // the inputs' first texture is drawn from
    Texture1 = 1u << 1,
    Texture2 = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(EndViewPointViewFlag)

/// A view's points (0x158 bytes)
struct EndViewPointView {
    u8 reserved000[0x80] = {};
    agl::UniformBlock storage;          // +0x080: bound at the program's first storage slot
    u8 reserved108[0x138 - 0x108] = {};
    s32 pointCount = 0;                 // +0x138
    u8 reserved13c[4] = {};
    EndViewPoint* const* ppPoints = nullptr;   // +0x140
    u8 reserved148[0x154 - 0x148] = {};
    EndViewPointViewFlag flags = EndViewPointViewFlag::None;  // +0x154
    u8 elementIndex = 0;                // +0x155
    u8 reserved156[2] = {};
};
static_assert(NN_OFFSETOF(EndViewPointView, pointCount) == 0x138);
static_assert(NN_OFFSETOF(EndViewPointView, flags) == 0x154);
static_assert(sizeof(EndViewPointView) == 0x158);

/// The points pass_end_view_images draws, a list a view
struct EndViewPoints {
    struct Programs {
        u8 reserved00[8] = {};
        const agl::ShaderProgramVariations* pVariations = nullptr;   // +0x08
    };

    u8 reserved00[8] = {};
    u32 viewCount = 0;                  // +0x08 (compared unsigned)
    u8 reserved0c[4] = {};
    EndViewPointView* pViews = nullptr; // +0x10
    const Programs* pPrograms = nullptr;   // +0x18
    u8 reserved20[8] = {};
    nn::os::MutexType mutex;            // +0x28

    /// What they are drawn with
    struct Inputs {
        const agl::TextureData* pTexture0 = nullptr;   // +0x00: its type picks the program's options too
        const agl::TextureData* pTexture1 = nullptr;   // +0x08
        const agl::TextureData* pTexture2 = nullptr;   // +0x10
        s32 width = 0;                  // +0x18
        s32 height = 0;                 // +0x1c
        u8 filter = 0;                  // +0x20: the sampler's magnification and minification filter
        u8 wrapMode = 0;                // +0x21: 1: every wrap mode 1 (meaning U)
    };

    /// The view's points, one draw each, into no target, under the mutex; nothing without points (end_view_points_draw)
    GUEST_REPLACE(end_view_points_draw) void Draw(agl::DrawHolder& holder, const Inputs& inputs, u32 viewSlot);
};
static_assert(NN_OFFSETOF(EndViewPoints, mutex) == 0x28);

}  // namespace gsys
