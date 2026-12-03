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
    const agl::RegisteredTextureData* pGuide = nullptr;   // +0x5f8: the blur that repeats reads it too (meaning U)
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

/// The screen space occlusion's object. How the methods differ is not known
struct ScreenSpaceOcclusion : agl::utl::ParameterList {
    enum Method : s32 { Method_Volume = 0, Method_Search = 1, Method_SearchLevels = 2 };   // (the names are guesses)
    static constexpr s32 BlurKind_Bell = 1;   // with the search methods; else the blur repeats

    /// What a view's draw is given
    struct DrawArg {
        SsOcclusionCamera camera;
        u32 viewIndex = 0;
        u32 width = 0;
        u32 height = 0;
        const agl::RegisteredTextureData* pDepth = nullptr;
    };

    ScreenSpaceOcclusion();   // (engine function, not ported)
    void Init(u32 viewCount, sead::Heap* pHeap);   // (engine function, not ported)
    /// The occlusion of a view into its texture (f_80947380)
    void Draw(agl::DrawHolder& holder, const DrawArg& arg);

    ScreenSpaceOcclusionRecord& GetView(u32 viewIndex) const { return pRecords[viewIndex < recordCount ? viewIndex : 0]; }

    /// A sample of the volume method
    struct Sample {
        f32 unk00[2] = {};
        f32 scale = 0.0f;   // 1 / half its size
        f32 unk0c = 0.0f;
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
    agl::utl::Parameter<u8> isOn;                                // +0x4d0: 0: nothing; 1: the view shows the result too
    agl::utl::Parameter<s32> method;                             // +0x4f0: Method_*
    agl::utl::Parameter<f32> maxDistance;                        // +0x510: nothing behind it (with a depth target)
    agl::utl::Parameter<f32> unk530;                             // +0x530
    agl::utl::Parameter<f32> unk550;                             // +0x550
    agl::utl::Parameter<f32> blurUnk570;                         // +0x570
    agl::utl::Parameter<f32> unk590;                             // +0x590
    agl::utl::Parameter<f32> blurUnk5B0;                         // +0x5b0
    agl::utl::Parameter<s32> volumeSampleCount;                  // +0x5d0
    agl::utl::Parameter<f32> radius;                             // +0x5f0
    agl::utl::Parameter<f32> unk610;                             // +0x610
    agl::utl::Parameter<f32> unk630;                             // +0x630
    agl::utl::Parameter<f32> unk650;                             // +0x650
    agl::utl::Parameter<f32> unk670;                             // +0x670
    agl::utl::Parameter<s32> sampleCount;                        // +0x690
    agl::utl::Parameter<s32> blurKind;                           // +0x6b0
    agl::utl::Parameter<f32> bellUnk6D0;                         // +0x6d0
    agl::utl::Parameter<s32> bellSize;                           // +0x6f0: the weights are two more
    agl::utl::Parameter<u8> hasDepthLevels;                      // +0x710: the depth's lower levels are made and read
    agl::utl::Parameter<s32> depthLevels;                        // +0x730
    agl::utl::Parameter<u32> unk750;                             // +0x750
    agl::utl::Parameter<u8> unk770;                              // +0x770: an option of the search's program
    agl::utl::Parameter<f32> unk790;                             // +0x790
    agl::utl::Parameter<s32> repeatCount;                        // +0x7b0: of the blur that repeats
    agl::utl::Parameter<s32> halfRepeatCount;                    // +0x7d0: the same at half the size, into a second level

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
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, isOn) == 0x4d0);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, sampleCount) == 0x690);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, halfRepeatCount) == 0x7d0);

/// The occlusion of a view, when the scene has one; the view shows it (pass_ao_bilateral)
void DrawSsOcclusion(agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config, SunShadowModule& shadow);

}  // namespace gsys
