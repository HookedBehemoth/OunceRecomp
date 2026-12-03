#pragma once

#include "agl/agl_DrawRecord.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// The formats of a pass's targets, as a pass key has them
struct ReflectionChannels {
    u8 colors[8] = {};
    u8 depth = 0;
    u8 unk09 = 0;
};
static_assert(sizeof(ReflectionChannels) == 0xa);

/// Draws what is mirrored, fades it out with the distance, makes it smaller and blurs it
struct Reflection : ReflectionTarget {
    void Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::RenderBuffer& viewBuffer);   // pass_reflection
    ReflectionChannels GetChannels() const;                                                  // pass_reflection_channels

    u8 unk338[0x350 - sizeof(ReflectionTarget)] = {};
    f32 reduction[2] = {};         // +0x350
    u8 unk358[0x3a8 - 0x358] = {};
    const void* pVirtuals = nullptr;   // +0x3a8: of the callback that draws the models (an object in here)
};
static_assert(NN_OFFSETOF(Reflection, reduction) == 0x350);
static_assert(NN_OFFSETOF(Reflection, pVirtuals) == 0x3a8);

}  // namespace gsys
