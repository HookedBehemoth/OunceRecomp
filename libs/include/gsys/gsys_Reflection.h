#pragma once

#include "agl/agl_DrawRecord.h"
#include "engine/engine_Boundary.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// The formats of a pass's targets, as a pass key has them. The game's class is not trivially copyable (a destructor of
/// its own): pass_reflection_channels returns it in memory at x8, and libs' is the same
struct ReflectionChannels {
    /// the first color target's format and the depth's, the others none (f_8353a260)
    ReflectionChannels(u8 color, u8 depthFormat) : depth(depthFormat) { colors[0] = color; }
    ~ReflectionChannels();

    u8 colors[8] = {};
    u8 depth = 0;
    u8 reserved09 = 0;
};
inline ReflectionChannels::~ReflectionChannels() = default;
static_assert(sizeof(ReflectionChannels) == 0xa);

/// Draws what is mirrored, fades it out with the distance, makes it smaller and blurs it
struct Reflection : ReflectionTarget {
    void Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::RenderBuffer& viewBuffer);   // pass_reflection
    GUEST_REPLACE(pass_reflection_channels) ReflectionChannels GetChannels() const;

    u8 reserved338[0x350 - sizeof(ReflectionTarget)] = {};
    f32 reduction[2] = {};         // +0x350
    u8 reserved358[0x3a8 - 0x358] = {};
    const void* pVirtuals = nullptr;   // +0x3a8: of the callback that draws the models (an object in here)
    RenderPipeline* pDrawPipeline = nullptr;   // +0x3b0: the callback's pipeline and member function
    u64 drawFunction = 0;              // +0x3b8
    u64 drawFunctionAdjust = 0;        // +0x3c0
};
static_assert(NN_OFFSETOF(Reflection, reduction) == 0x350);
static_assert(NN_OFFSETOF(Reflection, pVirtuals) == 0x3a8);

}  // namespace gsys
