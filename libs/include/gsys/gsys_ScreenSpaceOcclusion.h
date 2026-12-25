#pragma once

#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_ParameterIO.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace agl {
struct ViewCamera;
}

namespace gsys {

struct RenderPassConfig;
struct RmViewRecord;
struct SunShadowModule;

/// A view's record of the screen space occlusion
struct ScreenSpaceOcclusionRecord {
    void* pTexture = nullptr;                        // +0x000: the result, a dynamic texture (null: none)
    void* pSearched = nullptr;                       // +0x008: what the search writes, a dynamic texture
    agl::RenderBuffer buffer;                        // +0x010: what is drawn into
    agl::TargetData target;                          // +0x078: its color target
    agl::RenderTargetDepth* pDepthTarget = nullptr;  // +0x180: used when it is as large as the result
    agl::TextureSamplerData sampler;                 // +0x188: the depth, what a blur reads, at last the result
    u8 isDepthReversed = 0;                          // +0x280: 1: the depth's far end is 0
    u8 reserved281[7] = {};
    void* pReducedDepth = nullptr;                   // +0x288: the depth with lower levels, a dynamic texture
    agl::RenderBuffer reducedBuffer;                 // +0x290
    agl::TargetData reducedTarget;                   // +0x2f8
    agl::TextureSamplerData reducedSampler;          // +0x400: the depth the search reads
    void* pMask = nullptr;                           // +0x4f8: a dynamic texture
    agl::TextureSamplerData maskSampler;             // +0x500
    const agl::TextureData* pGuide = nullptr;   // +0x5f8: the blur that repeats reads it too (meaning U)
    agl::TextureSamplerData guideSampler;            // +0x600
    agl::RenderBuffer* pGivenBuffer = nullptr;       // +0x6f8: drawn into in place of the record's own; the pass sets null
};
static_assert(NN_OFFSETOF(ScreenSpaceOcclusionRecord, buffer) == 0x10);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusionRecord, target) == 0x78);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusionRecord, pDepthTarget) == 0x180);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusionRecord, isDepthReversed) == 0x280);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusionRecord, reducedBuffer) == 0x290);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusionRecord, reducedSampler) == 0x400);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusionRecord, pGuide) == 0x5f8);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusionRecord, pGivenBuffer) == 0x6f8);
static_assert(sizeof(ScreenSpaceOcclusionRecord) == 0x700);

/// What the search needs of the view
struct SsOcclusionCamera {
    f32 nearDistance = 0.0f;
    f32 farDistance = 0.0f;
    f32 tangent = 0.0f;   // of half the view's height
    f32 aspect = 0.0f;
    bool isPerspective = false;

    /// From the camera's projection
    void Set(const agl::ViewCamera& camera);
    /// What the depth holds at the distance
    f32 CalcDepth(f32 distance, bool isReversed) const;
};

/// The screen space occlusion's object ("aglssao"). The parameters have the names it gives them
struct ScreenSpaceOcclusion : agl::utl::ParameterList {
    enum Method : s32 { Method_Volume = 0, Method_Alchemy = 1, Method_Scalable = 2 };  // (by the parameters they take)
    static constexpr s32 BlurKind_Bell = 1;   // with the search methods; else the blur repeats

    /// What a view's draw is given
    struct DrawArg {
        SsOcclusionCamera camera;
        u32 viewIndex = 0;
        u32 width = 0;
        u32 height = 0;
        const agl::TextureData* pDepth = nullptr;
    };

    ScreenSpaceOcclusion();   // (engine function, not ported)
    void Init(u32 viewCount, sead::Heap* pHeap);   // (engine function, not ported)
    /// The occlusion of a view into its texture (f_80947380)
    void Draw(agl::DrawHolder& holder, const DrawArg& arg);

    ScreenSpaceOcclusionRecord& GetView(u32 viewIndex) const { return pRecords[viewIndex < recordCount ? viewIndex : 0]; }

    /// A sample of the volume method
    struct Sample {
        f32 reserved00[2] = {};
        f32 scale = 0.0f;   // 1 / half its size
        f32 reserved0c = 0.0f;
    };
    static constexpr s32 MaxSamples = 9;

    u8 reserved048[0x178] = {};
    u32 recordCount = 0;                                         // +0x1c0: a view past it: record 0
    u8 reserved1C4[4] = {};
    ScreenSpaceOcclusionRecord* pRecords = nullptr;              // +0x1c8: one per view
    f32 unk1D0 = 0.0f;                                           // +0x1d0
    Sample samples[MaxSamples] = {};                             // +0x1d4
    f32 sampleSizes[MaxSamples] = {};                            // +0x264
    u8 reserved288[4] = {};
    s32 lowerLevels = 0;                                         // +0x28c: the depth's, of the methods without their own
    s32 maskLevels = 0;                                          // +0x290: at least so many, when there is a mask
    u8 hasMask = 0;                                              // +0x294
    u8 reserved295[0xc3] = {};
    agl::TextureSamplerData unk358;                              // +0x358: a texture of the volume method
    u8 reserved450[0x20] = {};
    agl::utl::IParameterObj params;                              // +0x470: "ssao_parameter"
    u8 reserved4A8[0x28] = {};
    agl::utl::Parameter<u8> isEnable;                            // +0x4d0: is_enable (1: the view shows it)
    agl::utl::Parameter<s32> ssaoType;                           // +0x4f0: ssao_type: Method_*
    agl::utl::Parameter<f32> aoFar;                              // +0x510: ao_far: none behind it
    agl::utl::Parameter<f32> radius;                             // +0x530: radius
    agl::utl::Parameter<f32> distAttn;                           // +0x550: dist_attn
    agl::utl::Parameter<f32> density;                            // +0x570: density
    agl::utl::Parameter<f32> variableDistMin;                    // +0x590: variable_dist_min
    agl::utl::Parameter<f32> depthOffset;                        // +0x5b0: depth_offset
    agl::utl::Parameter<s32> samplePairNum;                      // +0x5d0: sample_pair_num
    agl::utl::Parameter<f32> alchemyRadius;                      // +0x5f0: alchemy_radius
    agl::utl::Parameter<f32> alchemyMaxRadius;                   // +0x610: alchemy_max_radius
    agl::utl::Parameter<f32> alchemyBias;                        // +0x630: alchemy_bias
    agl::utl::Parameter<f32> alchemyDetectionIntensity;          // +0x650: alchemy_detection_intensity
    agl::utl::Parameter<f32> alchemyDensity;                     // +0x670: alchemy_density
    agl::utl::Parameter<s32> alchemySamplePairNum;               // +0x690: alchemy_sample_pair_num
    agl::utl::Parameter<s32> alchemyBlurType;                    // +0x6b0: alchemy_blur_type: BlurKind_*
    agl::utl::Parameter<f32> alchemyBilateralDepthThreshold;     // +0x6d0: alchemy_bilateral_depth_threshold
    agl::utl::Parameter<s32> alchemyBilateralBlurKernel;         // +0x6f0: alchemy_bilateral_blur_kernel
    agl::utl::Parameter<u8> scalableUseMipDepth;                 // +0x710: scalable_use_mip_depth
    agl::utl::Parameter<s32> scalableNumMipDepth;                // +0x730: scalable_num_mip_depth
    agl::utl::Parameter<u32> scalableMipBias;                    // +0x750: scalable_mip_bias
    agl::utl::Parameter<u8> scalableUseFalloff;                  // +0x770: scalable_use_falloff
    agl::utl::Parameter<f32> scalablePowerExponent;              // +0x790: scalable_power_exponent
    agl::utl::Parameter<s32> blurNum;                            // +0x7b0: blur_num
    agl::utl::Parameter<s32> mipBlurNum;                         // +0x7d0: mip_blur_num: at half the size

private:
    class Recorder;
};
static_assert(sizeof(ScreenSpaceOcclusion) == 0x7f0);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, pRecords) == 0x1c8);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, samples) == 0x1d4);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, sampleSizes) == 0x264);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, hasMask) == 0x294);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, unk358) == 0x358);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, params) == 0x470);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, isEnable) == 0x4d0);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, alchemySamplePairNum) == 0x690);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, mipBlurNum) == 0x7d0);

/// The occlusion of a view, when the scene has one; the view shows it (pass_ao_bilateral)
void DrawSsOcclusion(agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config, SunShadowModule& shadow);

}  // namespace gsys
