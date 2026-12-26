#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"

// The shadow pre-pass: the sun's shadow of every pixel of the view, drawn into a picture of its own

namespace gsys {

struct RenderPassConfig;

/// What a view's pre-pass is drawn with
struct ShadowPrepassValues {
    nn::util::MatrixRowMajor4x4f cascades[3] = {};   // +0x000: from the view to the cascades' maps
    nn::util::Float4 direction = {};                 // +0x0c0: the light's in the view's space, w 0
    f32 splits[3] = {};                              // +0x0d0: the cascades' far distances
    u8 reserved0dc[4] = {};
    f32 mapTexelSize[2] = {};                        // +0x0e0
    f32 dynamicFadeStart = 0.0f;                     // +0x0e8: the distance from which the cascades' shadow fades
    f32 dynamicFadeScale = 0.0f;                     // +0x0ec: 1 over the fade's length
    f32 faceNormalBias = 0.0f;                       // +0x0f0
    f32 normal2ShadowRatio = 0.0f;                   // +0x0f4
    f32 normal2ShadowMul = 0.0f;                     // +0x0f8
    f32 pcfWidth = 0.0f;                             // +0x0fc
    nn::util::MatrixRowMajor4x4f staticShadow = {};  // +0x100: from the view to the static shadow's map
    f32 staticEsmExponent = 0.0f;                    // +0x140
    f32 staticFadeStart = 0.0f;                      // +0x144
    f32 staticFadeScale = 0.0f;                      // +0x148
    f32 staticShadowBias = 0.0f;                     // +0x14c
    u8 reserved150[0x160] = {};
};
static_assert(NN_OFFSETOF(ShadowPrepassValues, splits) == 0xd0);
static_assert(NN_OFFSETOF(ShadowPrepassValues, mapTexelSize) == 0xe0);
static_assert(NN_OFFSETOF(ShadowPrepassValues, staticShadow) == 0x100);
static_assert(NN_OFFSETOF(ShadowPrepassValues, staticShadowBias) == 0x14c);
static_assert(sizeof(ShadowPrepassValues) == 0x2b0);

/// More of them
struct ShadowPrepassMoreValues {
    ViewBlockFrustum frustum = {};
    u8 reserved224[0x1c] = {};
};
static_assert(sizeof(ShadowPrepassMoreValues) == 0x240);

/// A view's record of the pre-pass, with its textures
struct ShadowPrepassRecord {
    agl::TextureSamplerData depthSampler;         // +0x000
    agl::TextureSamplerData mapSampler;           // +0x0f8: on the sun shadow's map
    agl::TextureSamplerData sampler;              // +0x1f0
    void* pTexture = nullptr;                     // +0x2e8: the picture, a dynamic texture, as the others
    agl::RenderBuffer buffer;                     // +0x2f0
    agl::TargetData target;                       // +0x358
    agl::TextureSamplerData temporarySampler;     // +0x460
    void* pTemporary = nullptr;                   // +0x558
    agl::RenderBuffer temporaryBuffer;            // +0x560
    agl::TargetData temporaryTarget;              // +0x5c8
    agl::TextureSamplerData halfSamplers[2];      // +0x6d0
    void* pHalves[2] = {};                        // +0x8c0
    agl::RenderBuffer halfBuffers[2];             // +0x8d0
    agl::TargetData halfTargets[2];               // +0x9a0
    agl::RenderBuffer levelBuffer;                // +0xbb0: of the texture's second level
    agl::TargetData levelTarget;                  // +0xc18
    u8 reservedd20[0xe28 - 0xd20] = {};
    const agl::TextureData* pMap = nullptr;   // +0xe28: the sun shadow's map
    agl::TextureSamplerData* pStaticMap = nullptr;      // +0xe30
    agl::TextureSamplerData* pUnke38 = nullptr;         // +0xe38: both or none
    agl::TextureSamplerData* pUnke40 = nullptr;         // +0xe40
    s32 cascadeCount = 0;                         // +0xe48
    u8 reservede4c[4] = {};
    agl::TextureSamplerData shownSampler;         // +0xe50: with its channels in another order
    u8 isDrawn = 0;                               // +0xf48
    u8 isFreed = 0;                               // +0xf49
    u8 reservedf4a[2] = {};
    u32 options = 0;                              // +0xf4c: what the textures were made with
    agl::TextureSamplerData* pSsOcclusion = nullptr;   // +0xf50
    agl::TextureSamplerData* pEdgeAdjust = nullptr;    // +0xf58
    nn::util::MatrixRowMajor4x3f worldToView = {};     // +0xf60
    nn::util::MatrixRowMajor4x3f viewToWorld = {};     // +0xf90
    f32 scale = 0.0f;                             // +0xfc0: of the size
    nn::util::Float3 direction = {};              // +0xfc4: the light's
    f32 directionW = 0.0f;                        // +0xfd0
    u32 staticMode = 0;                           // +0xfd4: of the static shadow
    u8 isDepthReversed = 0;                       // +0xfd8
    u8 reservedfd9[3] = {};
    ShadowPrepassValues values;                   // +0xfdc
    ShadowPrepassMoreValues moreValues;           // +0x128c
    u8 reserved14cc[4] = {};
};
static_assert(NN_OFFSETOF(ShadowPrepassRecord, pTexture) == NN_OFFSETOF(LightDirectionRecord, pTexture));
static_assert(NN_OFFSETOF(ShadowPrepassRecord, target) == 0x358);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, pTemporary) == 0x558);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, halfBuffers) == 0x8d0);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, levelTarget) == 0xc18);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, pMap) == 0xe28);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, cascadeCount) == 0xe48);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, shownSampler) == 0xe50);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, isDrawn) == NN_OFFSETOF(LightDirectionRecord, isDrawn));
static_assert(NN_OFFSETOF(ShadowPrepassRecord, pSsOcclusion) == 0xf50);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, viewToWorld) == 0xf90);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, scale) == 0xfc0);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, direction) == NN_OFFSETOF(LightDirectionRecord, direction));
static_assert(NN_OFFSETOF(ShadowPrepassRecord, values) == 0xfdc);
static_assert(NN_OFFSETOF(ShadowPrepassRecord, moreValues) == 0x128c);
static_assert(sizeof(ShadowPrepassRecord) == sizeof(LightDirectionRecord));

namespace scene {

/// The pre-pass' resolutionMode: the depth it reads
enum class ShadowPrepassResolution : s32 {
    Full = 0,
    Half = 1,   // the reduced depth
};

/// The receiver of the sun shadow's light direction, with the fields after it: the pre-pass' parameters (the "aglshpp"
/// parameter object's values, named as its parameters are, each 0x20 bytes from +0x230)
struct ReceiverWithMode : LightDirectionReceiver {
    u8 reserved250[0x18] = {};                      // (is_enable's value is the base's +0x248)
    ShadowPrepassResolution resolutionMode = ShadowPrepassResolution::Full;   // +0x268: not Full: the reduced depth is read
    u8 reserved26c[0x1c] = {};
    s32 screenSpaceBlurType = 0;                    // +0x288: not 0; 1: the picture is blurred
    u8 reserved28c[0x1c] = {};
    s32 screenSpaceBlurWidth = 0;                   // +0x2a8
    u8 reserved2ac[0x1c] = {};
    s32 screenSpaceBlurRepNum = 0;                  // +0x2c8: mScreenSpaceBlurRepNum
    u8 reserved2cc[0x1c] = {};
    f32 pcfWidth = 0.0f;                            // +0x2e8
    u8 reserved2ec[0x1c] = {};
    u8 useStaticDepthShadow = 0;                    // +0x308: 1: the static shadow too (bit 0 and bit 0 of three others: the textures have more channels)
    u8 reserved309[0x1f] = {};
    u8 useUpdatableStaticDepthShadow = 0;           // +0x328: bit 0: the static shadow is not drawn here
    u8 reserved329[0x1f] = {};
    u8 useDecalAo = 0;                              // +0x348
    u8 reserved349[0x1f] = {};
    u8 useDecalTrailSignedR = 0;                    // +0x368: is_UseDecalTrailSignedR: 1: R is halved in the values
    u8 reserved369[0x1f] = {};
    u8 useDecalTrailSignedB = 0;                    // +0x388: is_UseDecalTrailSignedB: 1: B is halved in the values
    u8 reserved389[0x1f] = {};
    u8 useFarFade = 0;                              // +0x3a8
    u8 reserved3a9[0x1f] = {};
    f32 dynamicShadowFarFadeStart = 0.0f;           // +0x3c8
    u8 reserved3cc[0x1c] = {};
    f32 dynamicShadowFarFadeEnd = 0.0f;             // +0x3e8
    u8 reserved3ec[0x1c] = {};
    f32 staticShadowFarFadeStart = 0.0f;            // +0x408
    u8 reserved40c[0x1c] = {};
    f32 staticShadowFarFadeEnd = 0.0f;              // +0x428
    u8 reserved42c[0x1c] = {};
    u8 useDepth2Normal = 0;                         // +0x448
    u8 reserved449[0x1f] = {};
    u8 useDepth2NormalBlur = 0;                     // +0x468: bit 0: the second channel is blurred also with useDepth2Normal
    u8 reserved469[0x1f] = {};
    f32 normal2ShadowRatio = 0.0f;                  // +0x488
    u8 reserved48c[0x1c] = {};
    f32 normal2ShadowMul = 0.0f;                    // +0x4a8
    u8 reserved4ac[0x1c] = {};
    f32 faceNormalBias = 0.0f;                      // +0x4c8
    u8 reserved4cc[0x1c] = {};
    u8 useMipLevelBlur = 0;                         // +0x4e8: 1
    u8 reserved4e9[0x1f] = {};
    u8 useMipLevelBlurReduce = 0;                   // +0x508: not 0: the half size is a quarter
    u8 reserved509[0x1f] = {};
    s32 mipBlurWidth = 0;                           // +0x528
    u8 reserved52c[0x1c] = {};
    s32 mipBlurRepNum = 0;                          // +0x548
    u8 reserved54c[0x1c] = {};
    u8 usePreCombSsao = 0;                          // +0x568
    u8 reserved569[0x1f] = {};
    u8 useFarDepthTest = 0;                         // +0x588: 1: drawn only where there is a surface
    u8 reserved589[0x1f] = {};
    f32 farDepthTestDist = 0.0f;                    // +0x5a8: is_farDepthTestDist
    u8 reserved5ac[0x1c] = {};
    s32 pcfShaderType = 0;                          // +0x5c8: is_PcfShaderType: 1: pcfSampleNum chooses the program
    u8 reserved5cc[0x1c] = {};
    u32 pcfSampleNum = 0;                           // +0x5e8: is_PcfSampleNum: which of three, with pcfShaderType
    u8 reserved5ec[0x4] = {};
    s32 cascadeCount = 0;   // +0x5f0: not 0: in place of the sun shadow's
    u8 reserved5f4[4] = {};

    /// The frame's textures of the light's direction, with their samplers and targets
    /// @return the buffer of the main one; null when off
    GUEST_REPLACE() agl::RenderBuffer* AllocateTextures(agl::DrawHolder& holder, u32 viewSlot, u32 width, u32 height);
    /// What the pre-pass is told of the view: its frustum, the light in its space, the fades
    void BindView(u32 viewSlot, const sead::Frustum& frustum);
    ShadowPrepassRecord& GetRecord(u32 viewSlot) const {
        return reinterpret_cast<ShadowPrepassRecord&>(pRecords[viewSlot < recordCount ? viewSlot : 0]);
    }
};
static_assert(NN_OFFSETOF(ReceiverWithMode, screenSpaceBlurType) == 0x288);
static_assert(NN_OFFSETOF(ReceiverWithMode, useStaticDepthShadow) == 0x308);
static_assert(NN_OFFSETOF(ReceiverWithMode, useDepth2Normal) == 0x448);
static_assert(NN_OFFSETOF(ReceiverWithMode, useMipLevelBlur) == 0x4e8);
static_assert(NN_OFFSETOF(ReceiverWithMode, usePreCombSsao) == 0x568);
static_assert(NN_OFFSETOF(ReceiverWithMode, pcfSampleNum) == 0x5e8);
static_assert(sizeof(ReceiverWithMode) == sizeof(ShadowPrePassParams));

}  // namespace scene

/// The pre-pass of a view; after it the view shows its picture (pass_shadow_after_ao)
void DrawShadowPrepass(SunShadowModule& shadow, agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config);

}  // namespace gsys
