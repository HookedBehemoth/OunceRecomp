#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_OcclusionDepth.h"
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

/// The search's block, one a view
struct SsaoDetectUniform {
    /// The search's radius
    void SetRadius(f32 newRadius);
    /// The samples, and the turns of their spiral
    void SetSampleCount(u32 count);

    f32 radius = 0.0f;                            // +0x000
    f32 invRadiusSquare = 0.0f;                   // +0x004
    f32 unk008 = 0.0f;                            // +0x008
    f32 unk00c = 0.0f;                            // +0x00c
    f32 spiralAngle = 0.0f;                       // +0x010: the whole turn of the samples' spiral
    f32 unk014 = 0.0f;                            // +0x014
    f32 unk018 = 0.0f;                            // +0x018
    u32 sampleCount = 0;                          // +0x01c
    f32 invSampleCount = 0.0f;                    // +0x020
    f32 unk024 = 0.0f;                            // +0x024
    f32 unk028 = 0.0f;                            // +0x028
    f32 unk02c = 0.0f;                            // +0x02c
    f32 unk030 = 0.0f;                            // +0x030
    u32 reserved034[3] = {};                      // +0x034
    agl::DepthGridView view;                      // +0x040
    nn::util::Float2 screenToViewScale{};         // +0x280: from a screen position (-1..1) to the view's at depth 1
    nn::util::Float2 screenToViewOffset{};        // +0x288
};
static_assert(NN_OFFSETOF(SsaoDetectUniform, view) == 0x40);
static_assert(sizeof(SsaoDetectUniform) == 0x290);

struct SsaoView {
    u8 reserved000[0x100] = {};
    agl::UniformBlock detectBlock;                // +0x100
    u8 reserved188[0x368 - 0x188] = {};
};
static_assert(NN_OFFSETOF(SsaoView, detectBlock) == 0x100);
static_assert(sizeof(SsaoView) == 0x368);

/// The screen-space ambient occlusion (the scene's +0xc28)
struct Ssao {
    /// The blur's weights and the next copy of its block
    void UpdateBlur();
    /// The next copy of a view's search block
    void UpdateView(const sead::Frustum& frustum, u32 viewIndex);

    u8 reserved000[0x1c0] = {};
    u32 viewCount = 0;                            // +0x1c0
    u8 pad1c4[4] = {};
    SsaoView* pViews = nullptr;                   // +0x1c8
    u8 reserved1d0[0x18] = {};
    u8 isOn = 0;                                  // +0x1e8: 1
    u8 reserved1e9[0x27] = {};
    agl::utl::Parameter<f32> unk210;              // +0x210
    agl::utl::Parameter<f32> radius;              // +0x230
    agl::utl::Parameter<f32> unk250;              // +0x250
    agl::utl::Parameter<f32> unk270;              // +0x270
    agl::utl::Parameter<f32> unk290;              // +0x290
    agl::utl::Parameter<f32> unk2b0;              // +0x2b0
    agl::utl::Parameter<s32> sampleCount;         // +0x2d0
    u8 reserved2f0[0x20] = {};
    agl::utl::Parameter<f32> blurUnk84;           // +0x310
    agl::utl::Parameter<s32> blurSize;            // +0x330: the weights are two more
    u8 reserved350[0x20] = {};
    agl::utl::Parameter<u32> unk370;              // +0x370
    agl::utl::Parameter<u32> unk390;              // +0x390
    u8 reserved3b0[0x20] = {};
    agl::utl::Parameter<f32> unk3d0;              // +0x3d0
    u8 reserved3f0[0x98] = {};
    agl::UniformBlock blurBlock;                  // +0x488
};
static_assert(NN_OFFSETOF(Ssao, viewCount) == 0x1c0);
static_assert(NN_OFFSETOF(Ssao, radius) == 0x230);
static_assert(NN_OFFSETOF(Ssao, unk3d0) == 0x3d0);
static_assert(NN_OFFSETOF(Ssao, isOn) == 0x1e8);
static_assert(NN_OFFSETOF(Ssao, blurUnk84) == 0x310);
static_assert(NN_OFFSETOF(Ssao, blurSize) == 0x330);
static_assert(NN_OFFSETOF(Ssao, blurBlock) == 0x488);

}  // namespace gsys
