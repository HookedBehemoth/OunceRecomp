#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"

namespace gsys {

/// Blurs the picture along what moved
struct MotionBlur {
    struct Textures {
        const agl::RegisteredTextureData* pWaitedFor = nullptr;
        agl::RegisteredTextureData* pColor = nullptr;   // +0x08: drawn over
    };

    /// (pass_motion_blur)
    void Draw(agl::DrawHolder& holder, const Textures& textures);

    agl::UniformBlock* pBlock = nullptr;
    u8 isSecondKind = 0;   // +0x08: the program's second option
    u8 reserved09[3] = {};
    s32 quality = 0;       // +0x0c: its first
    f32 value = 0.0f;      // +0x10
};
static_assert(NN_OFFSETOF(MotionBlur, quality) == 0xc);
static_assert(NN_OFFSETOF(MotionBlur, value) == 0x10);

}  // namespace gsys
