#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_ParameterIO.h"
#include "agl/agl_TextureSampling.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// The blur's block, as its shader reads it
struct SsaoBlurUniform {
    static constexpr u32 WeightCount = 8;

    nn::util::Float4 weights[WeightCount] = {};   // +0x00: x: of the pixel and of those beside it
    u32 count = 0;                                // +0x80
    f32 depthThreshold = 0.0f;                    // +0x84: cBilateralDepthThreshold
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
    f32 maxRadius = 0.0f;                         // +0x008: cMaxRadius
    f32 bias = 0.0f;                              // +0x00c: cBias
    f32 spiralAngle = 0.0f;                       // +0x010: the whole turn of the samples' spiral
    f32 detectIntensity = 0.0f;                   // +0x014: cDetectIntensity
    f32 intensity = 0.0f;                         // +0x018: cIntensity
    u32 sampleCount = 0;                          // +0x01c
    f32 invSampleCount = 0.0f;                    // +0x020
    f32 mipBias = 0.0f;                           // +0x024: cMipBias
    f32 maxMipLevel = 0.0f;                       // +0x028: cMaxMipLevel
    f32 maxViewZ = 0.0f;                          // +0x02c: cMaxViewZ
    f32 powerExponent = 0.0f;                     // +0x030: cPowerExponent
    u32 reserved034[3] = {};                      // +0x034
    agl::DepthGridView view;                      // +0x040
    nn::util::Float2 screenToViewScale{};         // +0x280: from a screen position (-1..1) to the view's at depth 1
    nn::util::Float2 screenToViewOffset{};        // +0x288
};
static_assert(NN_OFFSETOF(SsaoDetectUniform, view) == 0x40);
static_assert(sizeof(SsaoDetectUniform) == 0x290);

struct SsaoView {
    void* pTexture = nullptr;                     // +0x000: the result, a dynamic texture
    agl::TextureSamplerData sampler;              // +0x008: of it
    agl::UniformBlock detectBlock;                // +0x100
    void* pWorkA = nullptr;                       // +0x188: dynamic textures
    void* pWorkB = nullptr;                       // +0x190
    void* pWorkDepth = nullptr;                   // +0x198: the depth with its levels
    agl::TextureSamplerData input;                // +0x1a0: what the next dispatch reads
    agl::TextureImage output;                     // +0x298: what it writes
};
static_assert(NN_OFFSETOF(SsaoView, detectBlock) == 0x100);
static_assert(NN_OFFSETOF(SsaoView, pWorkA) == 0x188);
static_assert(NN_OFFSETOF(SsaoView, output) == 0x298);
static_assert(sizeof(SsaoView) == 0x368);

/// The screen-space ambient occlusion (the scene's +0xc28)
struct Ssao {
    /// The blur's weights and the next copy of its block
    GUEST_REPLACE(blocks_ssao_blur) void UpdateBlur();
    /// The next copy of a view's search block
    GUEST_REPLACE(blocks_ssao_view) void UpdateView(const sead::Frustum& frustum, u32 viewIndex);
    /// The frame's texture of the result (pass_ssao)
    void AllocateTexture(agl::DrawHolder& holder, u32 width, u32 height, u32 viewIndex);
    /// The textures in between (pass_ssao_work)
    void AllocateWork(agl::DrawHolder& holder, u32 width, u32 height, u32 viewIndex);
    /// The search and the blur, from a depth texture (pass_ssao_chain)
    void Dispatch(agl::DrawHolder& holder, const agl::TextureData& depth, u32 viewIndex);

    u8 reserved000[0x1c0] = {};
    u32 viewCount = 0;                            // +0x1c0
    u8 pad1c4[4] = {};
    SsaoView* pViews = nullptr;                   // +0x1c8
    u8 reserved1d0[0x18] = {};
    u8 isOn = 0;                                  // +0x1e8: 1
    u8 reserved1e9[7] = {};
    agl::utl::Parameter<u32> unk1f0;              // +0x1f0
    agl::utl::Parameter<f32> maxViewZ;            // +0x210
    agl::utl::Parameter<f32> radius;              // +0x230
    agl::utl::Parameter<f32> maxRadius;           // +0x250
    agl::utl::Parameter<f32> bias;                // +0x270
    agl::utl::Parameter<f32> detectIntensity;     // +0x290
    agl::utl::Parameter<f32> intensity;           // +0x2b0
    agl::utl::Parameter<s32> sampleCount;         // +0x2d0
    agl::utl::Parameter<u32> blurKind;            // +0x2f0: BlurKind_*
    agl::utl::Parameter<f32> blurDepthThreshold;  // +0x310
    agl::utl::Parameter<s32> blurSize;            // +0x330: the weights are two more
    agl::utl::Parameter<bool> hasDepthLevels;     // +0x350: the search reads the depth's levels
    agl::utl::Parameter<u32> maxMipLevel;         // +0x370
    agl::utl::Parameter<u32> mipBias;             // +0x390
    agl::utl::Parameter<bool> unk3b0;             // +0x3b0: an option of the search's program
    agl::utl::Parameter<f32> powerExponent;       // +0x3d0
    agl::utl::Parameter<s32> repeatCount;         // +0x3f0: of the first kind of blur
    agl::utl::Parameter<u32> hasLevels;           // +0x410: the result has a second level
    u8 reserved430[0x58] = {};
    agl::UniformBlock blurBlock;                  // +0x488
    const agl::ShaderProgram* pDetectProgram = nullptr;   // +0x510: programs with variations
    const agl::ShaderProgram* pRepeatProgram = nullptr;   // +0x518
    const agl::ShaderProgram* pBlurProgram = nullptr;     // +0x520
    const agl::ShaderProgram* pCopyProgram = nullptr;     // +0x528

    SsaoView& GetView(u32 viewIndex) const { return pViews[viewIndex < viewCount ? viewIndex : 0]; }

    static constexpr u32 BlurKind_Repeat = 0;
    static constexpr u32 BlurKind_Bell = 1;

private:
    class Recorder;
};
static_assert(NN_OFFSETOF(Ssao, viewCount) == 0x1c0);
static_assert(NN_OFFSETOF(Ssao, radius) == 0x230);
static_assert(NN_OFFSETOF(Ssao, powerExponent) == 0x3d0);
static_assert(NN_OFFSETOF(Ssao, isOn) == 0x1e8);
static_assert(NN_OFFSETOF(Ssao, blurDepthThreshold) == 0x310);
static_assert(NN_OFFSETOF(Ssao, blurSize) == 0x330);
static_assert(NN_OFFSETOF(Ssao, unk1f0) == 0x1f0);
static_assert(NN_OFFSETOF(Ssao, repeatCount) == 0x3f0);
static_assert(NN_OFFSETOF(Ssao, blurBlock) == 0x488);
static_assert(NN_OFFSETOF(Ssao, pCopyProgram) == 0x528);

}  // namespace gsys
