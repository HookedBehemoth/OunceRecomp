#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_ParameterIO.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// The blur's block, as its shader reads it
struct SsaoBlurUniform {
    static constexpr u32 WeightCount = 8;

    nn::util::Float4 weights[WeightCount] = {};   // +0x00: x: of the pixel and of those beside it
    u32 count = 0;                                // +0x80
    f32 unk84 = 0.0f;                             // +0x84
};
static_assert(NN_OFFSETOF(SsaoBlurUniform, count) == 0x80);

/// The screen-space ambient occlusion (the scene's +0xc28)
struct Ssao {
    /// The blur's weights and the next copy of its block
    void UpdateBlur();

    u8 reserved000[0x1e8] = {};
    u8 isOn = 0;                                  // +0x1e8: 1
    u8 reserved1e9[0x127] = {};
    agl::utl::Parameter<f32> blurUnk84;           // +0x310
    agl::utl::Parameter<s32> blurSize;            // +0x330: the weights are two more
    u8 reserved350[0x138] = {};
    agl::UniformBlock blurBlock;                  // +0x488
};
static_assert(NN_OFFSETOF(Ssao, isOn) == 0x1e8);
static_assert(NN_OFFSETOF(Ssao, blurUnk84) == 0x310);
static_assert(NN_OFFSETOF(Ssao, blurSize) == 0x330);
static_assert(NN_OFFSETOF(Ssao, blurBlock) == 0x488);

}  // namespace gsys
