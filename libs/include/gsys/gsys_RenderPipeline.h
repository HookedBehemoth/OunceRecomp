#pragma once

#include "engine/engine_Boundary.h"

#include "agl/agl_OutputObject.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_FilterAA.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_TextureData.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_DrawList.h"
#include "gsys/gsys_DynamicResolution.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderJobEvent.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_EnvObject.h"
#include "gsys/gsys_RenderPipelineSetup.h"
#include "gsys/gsys_RenderQueue.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Thread.h"
#include "nn/types.h"
#include "nn/util/util_ContainerOf.h"
#include "sead/sead_OffsetList.h"
#include "nn/util/util_EnumFlags.h"

// The render pipeline (the engine's layer L: [manager+0x38][i], render_pass_desc_init's x0): its queue sets (one per
// view, each with the six pass queues), its pass switches and its job list, the render jobs the schedulers run.
// Every offset in a comment is the engine's; unknown spans are reservedXXXX arrays. Grown with the ports that move
// here: the draw queue build (the schedulers' first job: the queues' sort keys, masks and order, the views' material
// groups), the pass setup (each view's pass keys, their registration and job entries) and the job cut and claim.

namespace agl::env {
struct CubeManager;
}  // namespace agl::env

namespace agl::lyr {
struct ListRecorder;
}

namespace gsys {

constexpr s32 RenderQueueCount = 6;

struct OutlineDepth;
struct Reflection;
/// The lights drawn before the shading (made with DepthShadowParam::createLightPrePass, which the game's model scene
/// configurations turn off)
enum class LightPrePassFlag : u32 {
    None = 0,
    On = 1u << 0,
    Freed = 1u << 1,   // a view's texture was given back while on
};
NN_UTIL_ENUM_FLAGS(LightPrePassFlag)
/// A light pre-pass view's state
enum class LightPrePassViewState : u32 {
    None = 0,
    Ended = 1u << 1,
    Reset = 1u << 2,   // the next end clears the low three bits instead
    LowBits = 7u,
};
NN_UTIL_ENUM_FLAGS(LightPrePassViewState)
struct LightPrePass {
    /// A view's
    struct View {
        u8 reserved000[0x5e8] = {};
        void* pTexture = nullptr;                 // +0x5e8: a dynamic texture
        u8 reserved5f0[0x9e8 - 0x5f0] = {};
        LightPrePassViewState state = LightPrePassViewState::None;   // +0x9e8
        u8 reserved9ec[0xa80 - 0x9ec] = {};
    };
    static_assert(NN_OFFSETOF(View, pTexture) == 0x5e8);
    static_assert(NN_OFFSETOF(View, state) == 0x9e8);
    static_assert(sizeof(View) == 0xa80);

    u8 reserved00[0xc] = {};
    LightPrePassFlag flags = LightPrePassFlag::None;   // +0x0c
    u8 reserved10[8] = {};
    u32 viewCount = 0;                            // +0x18: a view slot at or past it uses view 0
    u8 reserved1c[4] = {};
    View* pViews = nullptr;                       // +0x20

    /// The view's texture is given back and its state ended
    GUEST_REPLACE(object3100_view_end) void EndView(u32 viewSlot);
};
static_assert(NN_OFFSETOF(LightPrePass, flags) == 0x0c);
static_assert(NN_OFFSETOF(LightPrePass, pViews) == 0x20);
class ModelMaterialListener;   // gsys_ModelItems.h
class ModelInstanceListener;

/// RenderTargetChannel::flags
enum class RenderTargetChannelFlag : u8 {
    None = 0,
    Clear = 1u << 0,                              // its target is cleared
};
NN_UTIL_ENUM_FLAGS(RenderTargetChannelFlag)

/// A channel of a render target format (0x128 bytes): its byte and its place in a pass key's channel bytes
struct RenderTargetChannel {
    u32 value = 0;                                // +0x000: the format of its texture
    u8 reserved004[4] = {};
    agl::TargetData colorTarget;                  // +0x008: the G-buffer's target of the channel
    f32 clearColor[4] = {};                       // +0x110
    s8 slot = 0;                                  // +0x120: the key's channel byte it writes (0..9)
    RenderTargetChannelFlag flags = RenderTargetChannelFlag::None;  // +0x121
    u8 reserved122[6] = {};
};
static_assert(NN_OFFSETOF(RenderTargetChannel, colorTarget) == 0x8);
static_assert(NN_OFFSETOF(RenderTargetChannel, clearColor) == 0x110);
static_assert(NN_OFFSETOF(RenderTargetChannel, slot) == 0x120);
static_assert(sizeof(RenderTargetChannel) == 0x128);

/// A texture of the G-buffer
struct GBufferTexture {
    void* pTexture = nullptr;                     // +0x00: the dynamic texture
    agl::TextureSamplerData sampler;              // +0x08
};
static_assert(sizeof(GBufferTexture) == 0x100);

/// The G-buffer's textures and the buffer that draws into them (0x598 bytes)
struct GBufferSet {
    static constexpr s32 TextureCount = 5;

    GBufferTexture textures[TextureCount];        // +0x000: by the channel
    u32 channelMask = 0;                          // +0x500: bit c: channel c written
    u32 reserved504 = 0;
    agl::RenderBuffer buffer;                     // +0x508
    agl::Viewport viewport;                       // +0x570

    /// A channel's texture given back; the channel is not written any more
    void FreeTexture(s32 channel);
};
static_assert(NN_OFFSETOF(GBufferSet, channelMask) == 0x500);
static_assert(NN_OFFSETOF(GBufferSet, buffer) == 0x508);
static_assert(NN_OFFSETOF(GBufferSet, viewport) == 0x570);
static_assert(sizeof(GBufferSet) == 0x598);

/// What a view's pass setup gives the G-buffer merge (f_80675400: the render size's ratios and the like; the names
/// are guesses)
struct MergeViewParams {
    f32 reserved00[2] = {};
    s32 tileCounts[2] = {};                       // +0x08: the material ID depth draws one instance for each tile
    f32 reserved10[2] = {};
    f32 reserved18 = 0.0f;
    f32 reserved1c = 0.0f;
};
static_assert(sizeof(MergeViewParams) == 0x20);

/// A colour of the merge and whether it is used; and the material ID depth of its kind's channel
struct MergeColor {
    u8 enabled = 0;                               // +0x00: (0xff: not, to the material ID depth's program)
    u8 component = 0;                             // +0x01: the material ID depth's: the swizzle of its texture's
    u8 channel = 0;                               // +0x02: the material ID depth's: its G-buffer texture
    u8 flags = 0;                                 // +0x03: bit 0: the material ID depth's program's option 2
    f32 color[4] = {};                            // +0x04
};
static_assert(sizeof(MergeColor) == 0x14);

/// The merge block's data (member 0)
struct MergeBlockData {
    f32 clearColor[4];                            // +0x00: channel 2's
    u32 enabled[4];                               // +0x10: of the four colours
    f32 colors[4][4];                             // +0x20
    f32 depthMin;                                 // +0x60: -1, 0 with a 0..1 depth range
    u32 unk64[3];                                 // +0x64: 0
    MergeViewParams view;                         // +0x70
};
static_assert(sizeof(MergeBlockData) == 0x90);

/// The kinds of material ID depth a render target format makes (their textures' names)
enum class MaterialIdDepth : u32 {
    Default = 0,   // MaterialId
    PreOpa = 1,    // MaterialId(PreOpa)
    PreXlu = 2,    // MaterialId(PreXlu)
    User = 3,      // MaterialId(User)
};

/// A render target format's flags (+0x08)
enum class RenderTargetFormatFlag : u8 {
    None = 0,
    TileBlock = 1u << 1,        // pTileBlock is used
    HalfDepthClear = 1u << 2,   // the material ID depth is cleared to 0.5 and drawn once
};
NN_UTIL_ENUM_FLAGS(RenderTargetFormatFlag)

/// A view's render target format (0x15e0 bytes): the channels the pass keys take
struct RenderTargetFormat {
    static constexpr u32 Channel3 = 3;            // its byte is the pass config's, not the channel's
    static constexpr s32 ChannelCount = 5;
    static constexpr u32 AllChannels = (1u << ChannelCount) - 1;

    static constexpr s32 LinearDepthTarget = 7;   // the color target of a set's buffer that is the linear depth

    u8 reserved000[8] = {};
    RenderTargetFormatFlag flags = RenderTargetFormatFlag::None;   // +0x008
    u8 reserved009[7] = {};
    GBufferSet drawn;                             // +0x010: what the models draw
    GBufferSet merged;                            // +0x5a8: drawn over it later (either set: the G-buffer passes)
    RenderTargetChannel channels[ChannelCount];   // +0xb40
    agl::UniformBlock mergeBlock;                 // +0x1108: of the merge's program
    const agl::ShaderStorageBlock* pTileBlock = nullptr;   // +0x1190: with TileBlock, the material ID depth's: its
                                                          // draws one instance for each of mergeView's tiles
    agl::ShaderStorageBlock ownBlock;             // +0x1198: the material ID depth's when there is no tile block
    agl::TargetData colorTarget;                  // +0x1228: the object of the scene color's texture
    agl::RenderTargetDepth depthTarget;           // +0x1330: the object of the depth target's texture
    agl::RenderTargetDepth materialIdTarget;      // +0x1438: of the material ID depth
    agl::DynamicTexture* pMaterialIdTexture = nullptr;   // +0x1540
    u8 reserved1548[0x10] = {};
    MergeColor mergeColors[4];                    // +0x1558
    u32 gbufferWord[2] = {};                      // +0x15a8: the G-buffer keys' queueIndex (passes 7, 8)
    u32 gbufferWord28 = 0;                        // +0x15b0: their unk28
    u32 gbufferBlendWord[2] = {};                 // +0x15b4: the blend and Xlu keys' queueIndex (passes 9, 0xd)
    u32 gbufferBlendWord28 = 0;                   // +0x15bc: their unk28
    MergeViewParams mergeView;                    // +0x15c0: the last written

    /// Both sets' textures given back (f_80272420)
    void FreeTextures();
    /// The material ID of the set's G-buffer (the kind's channel's component) drawn as its buffer's depth, into the
    /// kind's texture, made again when the buffer's size changed and then cleared
    GUEST_REPLACE(gbuffer_material_id_depth_draw) void DrawMaterialIdDepth(agl::DrawHolder& holder, s32 setIndex,
                                                                           MaterialIdDepth kind);

    /// The next copy of the merge block: channel 2's clear colour, the merge colours, the depth range's minimum and
    /// the view's values, flushed; the values kept
    GUEST_REPLACE(gbuffer_merge_block_write) void WriteMergeBlock(const MergeViewParams& view);
};
static_assert(NN_OFFSETOF(RenderTargetFormat, drawn) == 0x10);
static_assert(NN_OFFSETOF(RenderTargetFormat, merged) == 0x5a8);
static_assert(NN_OFFSETOF(RenderTargetFormat, mergeBlock) == 0x1108);
static_assert(NN_OFFSETOF(RenderTargetFormat, channels) == 0xb40);
static_assert(NN_OFFSETOF(RenderTargetFormat, colorTarget) == 0x1228);
static_assert(NN_OFFSETOF(RenderTargetFormat, depthTarget) == 0x1330);
static_assert(NN_OFFSETOF(RenderTargetFormat, gbufferWord) == 0x15a8);
static_assert(NN_OFFSETOF(RenderTargetFormat, gbufferBlendWord) == 0x15b4);
static_assert(NN_OFFSETOF(RenderTargetFormat, mergeColors) == 0x1558);
static_assert(NN_OFFSETOF(RenderTargetFormat, flags) == 0x8);
static_assert(NN_OFFSETOF(RenderTargetFormat, pTileBlock) == 0x1190);
static_assert(NN_OFFSETOF(RenderTargetFormat, ownBlock) == 0x1198);
static_assert(NN_OFFSETOF(RenderTargetFormat, materialIdTarget) == 0x1438);
static_assert(NN_OFFSETOF(RenderTargetFormat, pMaterialIdTexture) == 0x1540);
static_assert(NN_OFFSETOF(RenderTargetFormat, mergeView) == 0x15c0);
static_assert(sizeof(RenderTargetFormat) == 0x15e0);

/// An object of a pass config entry's channel table: an agl::RenderTarget whose format is the channel's key byte
using RenderChannelObject = agl::RenderTarget;

/// RenderPassConfigEntry::flags
enum class RenderPassConfigEntryFlag : u32 {
    None = 0,
    GammaCopy = 1u << 0,   // the colour drawn before is copied with a gamma
    ToneMappedTarget = 1u << 1,   // pass 0x20 takes the main blocks (with its gate)
    DepthTargetChanged = 1u << 3,   // the depth target goes back to the format's
    HasSceneDepth = 1u << 4,   // the depth buffer was prepared in the frame
    LinearDepth = 1u << 5,   // the linear depths are made
    Orthographic = 1u << 6,
};
NN_UTIL_ENUM_FLAGS(RenderPassConfigEntryFlag)

/// RenderPassConfigEntry::flags6
enum class PassEntryEffectFlag : u8 {
    None = 0,
    HalfColor = 1u << 0,   // the half color is made at the start of step 5
    ReducedPass1e = 1u << 1,
    ReducedPass1f = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(PassEntryEffectFlag)

/// RenderPassConfigEntry::flags4
enum class DepthSizeAskFlag : u16 {
    None = 0,
    LinearFull = 1u << 0,
    LinearHalf = 1u << 1,
    LinearQuarter = 1u << 2,
    RawHalf = 1u << 3,
    RawQuarter = 1u << 4,
    // the sizes' scales are by the depth range, and the half size is made from the raw depth, before the full one
    EdgeAdjust = 1u << 11,
    BlurAdjust = 1u << 12,
    LateHalfColor = 1u << 15,   // the half color is made after the water, before the indirect passes
};
NN_UTIL_ENUM_FLAGS(DepthSizeAskFlag)

/// RenderPassConfigEntry::flags8
enum class DepthSizeFlag : u32 {
    None = 0,
    LinearFull = 1u << 0,   // what was made in the frame
    LinearHalf = 1u << 1,
    LinearQuarter = 1u << 2,
    RawHalf = 1u << 3,
    RawQuarter = 1u << 4,
    EdgeAdjust = 1u << 11,
    BlurAdjust = 1u << 12,   // DepthBufferDraw::blurAdjust was made
    Adjust = 3u << 11,   // the edge adjust (bit 11) and the blur adjust
};
NN_UTIL_ENUM_FLAGS(DepthSizeFlag)

/// A view's pass configuration (0x53d8 bytes): the scissors and viewports the keys copy
struct RenderPassConfigEntry {
    static constexpr s32 ChannelObjectCount = 9;

    RenderPassConfigEntryFlag flags = RenderPassConfigEntryFlag::None;  // +0x0000
    DepthSizeAskFlag flags4 = DepthSizeAskFlag::None;  // +0x0004
    PassEntryEffectFlag flags6 = PassEntryEffectFlag::None;  // +0x0006
    u8 reserved0007 = 0;
    DepthSizeFlag flags8 = DepthSizeFlag::None;   // +0x0008
    u32 unk0c[2] = {};                            // +0x000c: the view takes it in the 3D layer's step 4
    u8 reserved0014[4] = {};
    agl::Viewport preToneViewport;                // +0x0018
    agl::RenderBuffer preToneBuffer;              // +0x0040
    agl::TargetData preToneColorTarget;           // +0x00a8: a color target
    f32 preToneScale[2] = {};                     // +0x01b0: the target's size over the scene's
    agl::TextureFormat colorFormat = agl::TextureFormat::Invalid;   // +0x01b8: agl's
    u8 reserved1b9[3] = {};
    u8 reserved01bc[4] = {};
    agl::DepthBufferEx depthBuffer;               // +0x01c0: the view's occlusion depth
    agl::RenderBuffer targetBuffer;               // +0x3a00: an RmViewViewport, its rectangle the scissor
    agl::TargetData colorTarget;                  // +0x3a68: a color target
    agl::DynamicTexture* pColorTexture = nullptr;   // +0x3b70
    agl::TextureSamplerData blurTextureA;         // +0x3b78: what the motion and radial blur read (meaning U)
    agl::DynamicTexture* pMotionTexture = nullptr;  // +0x3c70: the motion buffer's dynamic texture
    agl::TextureSamplerData blurTextureB;         // +0x3c78: the motion buffer, a texture sampler
    agl::TargetData motionTarget;                 // +0x3d70: a color target
    agl::Viewport viewport;                       // +0x3e78
    agl::RenderBuffer halfColorBuffer;            // +0x3ea0: a render buffer, its rectangle the scissor B
    agl::TargetData halfColorTarget;              // +0x3f08: a color target
    agl::DynamicTexture* pHalfColorTexture = nullptr;   // +0x4010
    agl::TextureSamplerData halfColor;            // +0x4018: the half color, a texture sampler
    u8 reserved4110[0x4318 - 0x4110] = {};
    agl::Viewport viewportB;                      // +0x4318
    u8 reserved4340[0x10] = {};
    f32 scissorC[4] = {};                         // +0x4350
    u8 reserved4360[0x44b0 - 0x4360] = {};
    agl::DynamicTexture* pTexture44b0 = nullptr;    // +0x44b0
    u8 reserved44b8[0x47b8 - 0x44b8] = {};
    agl::Viewport viewportC;                      // +0x47b8
    agl::RenderBuffer reducedBuffer;              // +0x47e0: the reduced target's render buffer
    agl::TargetData reducedTarget;                // +0x4848: its color target
    agl::DynamicTexture* pReducedTexture = nullptr;   // +0x4950
    agl::TextureSamplerData reducedTexture;       // +0x4958: a texture sampler
    u8 reserved4a50[0x4c58 - 0x4a50] = {};
    agl::Viewport reducedViewport;                // +0x4c58
    agl::RenderBuffer quarterBuffer;              // +0x4c80: the quarter target's
    agl::TargetData quarterTarget;                // +0x4ce8: its color target
    agl::DynamicTexture* pQuarterTexture = nullptr;   // +0x4df0
    agl::TextureSamplerData quarterSampler;       // +0x4df8
    u8 reserved4ef0[0x50f8 - 0x4ef0] = {};
    agl::Viewport quarterViewport;                // +0x50f8
    agl::DynamicTexture* pDepthCopy = nullptr;    // +0x5120: the depth's copy (null: none)
    agl::TextureSamplerData softEdgeDepth;        // +0x5128: a texture sampler
    agl::ListEvent depthEvent;                    // +0x5220: the depth's copy is made
    u8 reserved5258[8] = {};
    agl::DynamicTexture* pAntiAliasingTexture = nullptr;   // +0x5260
    u8 reserved5268[0x5328 - 0x5268] = {};
    f32 renderScale[2] = {};                      // +0x5328: the 3D's size over the target's
    u8 reserved5330[8] = {};
    RenderTargetFormat* pFormat = nullptr;        // +0x5338
    agl::UniformBlock halfColorBlock;             // +0x5340
    f32 nearZ = 0.0f;                             // +0x53c8: the camera's
    f32 farZ = 0.0f;                              // +0x53cc
    u8 reserved53d0[8] = {};

    RmViewViewport* GetTargetViewport() { return &targetBuffer; }
    const RmViewViewport* GetTargetViewport() const { return &targetBuffer; }
};
static_assert(NN_OFFSETOF(RenderPassConfigEntry, depthEvent) == 0x5220);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, pTexture44b0) == 0x44b0);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, reducedTarget) == 0x4848);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, reducedViewport) == 0x4c58);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, quarterSampler) == 0x4df8);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, quarterViewport) == 0x50f8);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, flags6) == 0x6);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, unk0c) == 0xc);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, flags8) == 0x8);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, preToneBuffer) == 0x40);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, blurTextureA) == 0x3b78);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, blurTextureB) == 0x3c78);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, motionTarget) == 0x3d70);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, nearZ) == 0x53c8);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, colorFormat) == 0x1b8);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, halfColor) == 0x4018);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, pDepthCopy) == 0x5120);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, colorTarget) == 0x3a68);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, pColorTexture) == 0x3b70);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, halfColorBuffer) == 0x3ea0);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, halfColorTarget) == 0x3f08);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, pHalfColorTexture) == 0x4010);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, reducedBuffer) == 0x47e0);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, reducedTexture) == 0x4958);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, pAntiAliasingTexture) == 0x5260);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, renderScale) == 0x5328);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, halfColorBlock) == 0x5340);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, pFormat) == 0x5338);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, preToneViewport) == 0x18);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, preToneScale) == 0x1b0);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, depthBuffer) == 0x1c0);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, targetBuffer) == 0x3a00);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, viewport) == 0x3e78);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, viewportB) == 0x4318);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, scissorC) == 0x4350);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, viewportC) == 0x47b8);
static_assert(NN_OFFSETOF(RenderPassConfigEntry, pFormat) == 0x5338);
static_assert(sizeof(RenderPassConfigEntry) == 0x53d8);

/// RenderPassConfig::flags
enum class RenderPassConfigFlag : u32 {
    None = 0,
    ReducedPasses = 1u << 2,   // passes 0x1e (and with ReducedQuat 0x1f)
    ReducedQuat = 1u << 3,
    ReducedByDepth = 1u << 4,   // the reduced target's pixels are chosen by the depths (an option of the draw)
    QuarterIsLevel = 1u << 5,   // the quarter target is a level of the reduced one's texture
    NoHalfColorDraw = 1u << 10,
    HalfSecondSampler = 1u << 11,   // the half depth is drawn with the second sampler
    ToneTarget = 1u << 12,   // the tone target gate
    MotionBuffer = 1u << 13,   // (into ModelView's flags and pass 0x15's too)
    MotionFormat = 1u << 14,   // the motion buffer has the second format
    ForceTone = 1u << 17,   // the tone settings are forced
    EarlyLinearDepth = 1u << 20,   // the linear depth is drawn before the colour passes
    DepthCopyList = 1u << 21,   // the depth copy's list is a job of its own
};
NN_UTIL_ENUM_FLAGS(RenderPassConfigFlag)

/// RenderPassConfig::flags1c
enum class RenderPassConfigOption : u32 {
    None = 0,
    KeepReduced = 1u << 11,                       // the reduced target is not cleared
    NoDepthBarrier = 1u << 12,
};
NN_UTIL_ENUM_FLAGS(RenderPassConfigOption)

/// The pass config
/// What a view gives back (RenderPassConfig::FreeTargets): the depth's sizes by DepthSizeFlag's bits, then the G-buffer's
/// channels and the picture's copies
enum class ViewTarget : u32 {
    None = 0,
    LinearFull = 1u << 0,      // and its range, the edge adjust and the blur adjust
    LinearHalf = 1u << 1,      // and its range
    LinearQuarter = 1u << 2,   // and its range
    RawHalf = 1u << 3,         // and the pyramid, when it begins at the half size
    RawQuarter = 1u << 4,
    Drawn0 = 1u << 5,          // the drawn G-buffer's channels
    Drawn1 = 1u << 6,
    Drawn2 = 1u << 7,
    Drawn3 = 1u << 8,
    Drawn4 = 1u << 9,
    Drawn = Drawn0 | Drawn1 | Drawn2 | Drawn3 | Drawn4,
    Merged1 = 1u << 13,        // the merged G-buffer's second channel
    HalfColorAfterWater = 1u << 17,
    HalfColor = 0xfu << 15,    // (any of the bits)
    Motion = 1u << 19,
    All = 0xffffffff,
};
NN_UTIL_ENUM_FLAGS(ViewTarget)

struct RenderPassConfig {
    u8 reserved00[8] = {};
    u32 entryCount = 0;                           // +0x08: a view slot at or past it uses entry 0
    u8 reserved0c[4] = {};
    RenderPassConfigEntry* pEntries = nullptr;    // +0x10
    RenderPassConfigFlag flags = RenderPassConfigFlag::None;  // +0x18
    RenderPassConfigOption flags1c = RenderPassConfigOption::None;  // +0x1c
    u32 channelByte = 0;                          // +0x20: the keys' channel 0 byte (and channel 3's)
    u32 channelByte8 = 0;                         // +0x24: the keys' channel 8 byte
    agl::TextureFormat linearDepthFormat = agl::TextureFormat::Invalid;   // +0x28: agl's
    u8 reserved29[3] = {};
    agl::TextureFormat halfColorFormat = agl::TextureFormat::Invalid;     // +0x2c: agl's
    u8 reserved2d[3] = {};
    u32 reducedChannelByte8 = 0;                  // +0x30: the water and reduced keys' channel 8 byte
    u8 reserved34[8] = {};
    u32 reducedQuatChannelByte8 = 0;              // +0x3c

    /// The view's targets given back, those that it has; none counts as made in the frame any more (view_targets_free)
    GUEST_REPLACE(view_targets_free) void FreeTargets(u32 viewSlot, ViewTarget targets) const;
    GUEST_REPLACE(wait_view_depth) void WaitDepthEvent(agl::DrawHolder& holder, u32 viewIndex) const;
    u8 reserved40[4] = {};
    agl::TextureFormat reducedChannelByte = agl::TextureFormat::Invalid;   // +0x44: the water and reduced keys' channel 0 byte
    u8 reserved45[3] = {};
    u8 reserved48[0x84 - 0x48] = {};
    f32 reducedClearColor[4] = {};                // +0x84
    f32 linearScales[2] = {};                     // +0x94: (meaning U)
    u32 clearStencil = 0;                         // +0x9c
    u8 reserveda0[0x10] = {};
    u8 listener[0x20] = {};                       // +0xb0: a delegate, told of the reduced targets
    u16 listenerMask = 0;                         // +0xd0: a bit for each kind of event

    RenderPassConfigEntry& GetEntry(u32 viewSlot) const { return pEntries[viewSlot < entryCount ? viewSlot : 0]; }
};
static_assert(NN_OFFSETOF(RenderPassConfig, entryCount) == 0x08);
static_assert(NN_OFFSETOF(RenderPassConfig, pEntries) == 0x10);
static_assert(NN_OFFSETOF(RenderPassConfig, flags) == 0x18);
static_assert(NN_OFFSETOF(RenderPassConfig, flags1c) == 0x1c);
static_assert(NN_OFFSETOF(RenderPassConfig, channelByte) == 0x20);
static_assert(NN_OFFSETOF(RenderPassConfig, halfColorFormat) == 0x2c);
static_assert(NN_OFFSETOF(RenderPassConfig, reducedChannelByte8) == 0x30);
static_assert(NN_OFFSETOF(RenderPassConfig, reducedQuatChannelByte8) == 0x3c);
static_assert(NN_OFFSETOF(RenderPassConfig, reducedChannelByte) == 0x44);
static_assert(NN_OFFSETOF(RenderPassConfig, clearStencil) == 0x9c);
static_assert(NN_OFFSETOF(RenderPassConfig, listener) == 0xb0);
static_assert(NN_OFFSETOF(RenderPassConfig, listenerMask) == 0xd0);

/// A value of the options (0x20 bytes)
struct RenderOptionValue {
    f32 value = 0.0f;
    u8 reserved04[0x1c] = {};
};
static_assert(sizeof(RenderOptionValue) == 0x20);

/// An environment file's name buffer (the options' file entries' +0x110)
struct EnvFileName {
    char* pBuffer = nullptr;
    s32 size = 0;                         // +0x08: with its terminator
    u8 reserved0c[4] = {};
};

/// An environment file's object (0x308 bytes, the game's; the environment files' object makes them)
struct EnvFileObject {
    u8 reserved000[0x300] = {};
    EnvObjectSet* pObjects = nullptr;     // +0x300: its objects' set
};
static_assert(NN_OFFSETOF(EnvFileObject, pObjects) == 0x300);
static_assert(sizeof(EnvFileObject) == 0x308);

/// An environment file the options name, with objects of its own
struct RenderEnvFileOption {
    u8 reserved00[0x50] = {};
    u8 enabled = 0;                       // +0x50: 1: on
    u8 reserved51[0x1f] = {};
    s32 count = 0;                        // +0x70: 0: none
    u8 reserved74[0x1c] = {};
    s32 ambientCount = 0;                 // +0x90: its objects by type
    u8 reserved94[0x1c] = {};
    s32 directionalCount = 0;             // +0xb0
    u8 reservedb4[0x1c] = {};
    s32 hemisphereCount = 0;              // +0xd0
    u8 reservedd4[0x1c] = {};
    s32 fogCount = 0;                     // +0xf0
    u8 reservedf4[0x1c] = {};
    EnvFileName name;                     // +0x110
};
static_assert(NN_OFFSETOF(RenderEnvFileOption, fogCount) == 0xf0);
static_assert(NN_OFFSETOF(RenderEnvFileOption, name) == 0x110);

/// The render options (the pass setup's switches: 1 on), values of 0x20 bytes each. The names are the game's own (it
/// keeps their hashes, gfx_param_nodes_ctor); DeferredOptions is another part of the same class
struct RenderOptions {
    static constexpr s32 SunShadowPoint_First = 0;
    static constexpr s32 SunShadowPoint_AfterOpaque = 1;
    static constexpr s32 SunShadowPoint_AfterDepthGrid = 2;

    u8 reserved000[0x48] = {};
    s32 envBufferCounts[128] = {};                // +0x048: the environment objects by type (the build adds its own)
    s32 envBufferTotal = 0;                       // +0x248: their sum
    u32 unk24c = 0;                               // +0x24c: after the counts' sum; into EnvBufferCounts
    u8 reserved250[0x4c0 - 0x250] = {};
    u8 snapShot = 0;                              // +0x4c0: 1: the snapshot (the pipeline's object +0x3b68) is used
    u8 reserved4c1[0x5a0 - 0x4c1] = {};
    u8 gBuffer = 0;                               // +0x5a0: bit 0: no pass 6
    u8 reserved5a1[0x640 - 0x5a1] = {};
    u8 decal = 0;                                 // +0x640: 1: the item renderer's items are drawn
    u8 reserved641[0x680 - 0x641] = {};
    u8 occlusionQuery = 0;                        // +0x680: 1: the view phases' object +0x3b70 update
    u8 reserved681[0x6a0 - 0x681] = {};
    // +0x6a0: 0 or 1: into the cull's flags; 1: a barrier before the colour passes
    u8 zPrePassOcclusionQuery = 0;
    u8 reserved6a1[0x6c0 - 0x6a1] = {};
    u8 samplesPassedQuery = 0;   // +0x6c0: 0 or 1: into the cull's flags
    u8 reserved6c1[0x720 - 0x6c1] = {};
    u8 opaAlphamask = 0;   // +0x720: passes 0x15, 0x14
    u8 reserved721[0x760 - 0x721] = {};
    u8 depthSilhouette = 0;                       // +0x760: pass 0x13
    u8 reserved761[0x780 - 0x761] = {};
    u8 xluSeal = 0;                               // +0x780: pass 0x17
    u8 reserved781[0x7c0 - 0x781] = {};
    u8 xluWater = 0;                              // +0x7c0: passes 0x18, 0x19
    u8 reserved7c1[0x7e0 - 0x7c1] = {};
    u8 xlu = 0;                                   // +0x7e0: passes 0xa, 0xd, 0x16, 0x1a
    u8 reserved7e1[0x800 - 0x7e1] = {};
    u8 xluIndirect = 0;                           // +0x800: passes 0x1b..0x1d
    u8 reserved801[0x8c0 - 0x801] = {};
    u8 xluZPrePass = 0;                           // +0x8c0: 1: the translucent z pre-pass of step 7
    u8 reserved8c1[0x9a0 - 0x8c1] = {};
    u8 filterAa = 0;                              // +0x9a0: DeferredOptions::filterAa: 0 while the network enlarges the 3D
    u8 reserved9a1[0xa20 - 0x9a1] = {};
    u8 createSnapShot = 0;                        // +0xa20: 1: the build makes the pipeline's object +0x3b68
    u8 reserveda21[0xbe0 - 0xa21] = {};
    u8 createOcclusionQuery = 0;                  // +0xbe0: 1: the build makes the pipeline's object +0x3b70
    u8 reservedbe1[0xf30 - 0xbe1] = {};
    // +0xf30: into the environment files' setup, the only thing that is made with it
    u64 unkF30 = 0;
    u8 reservedf38[0xfa8 - 0xf38] = {};
    RenderEnvFileOption* pEnvFiles[8] = {};       // +0xfa8: null: none
    u8 reservedfe8[0x1008 - 0xfe8] = {};
    // +0x1008: the opaque, translucent and reversed models' offset and scale; the views' splitDistances
    RenderOptionValue polygonOffsets[6] = {};
    u8 reserved10c8[0x1188 - 0x10c8] = {};
    u8 zPrePassSelectable = 0;                    // +0x1188: PipelineObject38's state with a z pre-pass
    u8 reserved1189[0x11a8 - 0x1189] = {};
    // +0x11a8: bit 0 (with zPrePassSelectable): no texture for the depth of field
    u8 zPrePassSelectableDrawBeforeMat = 0;
    u8 reserved11a9[0x12c8 - 0x11a9] = {};
    u8 viewFrustumCluster = 0;                    // +0x12c8: the views have light clusters
    u8 reserved12c9[0x12e8 - 0x12c9] = {};
    s32 viewFrustumClusterListTypeNum = 0;   // +0x12e8: ViewFrustumClusterSetup's
    u8 reserved12ec[0x1308 - 0x12ec] = {};
    s32 viewFrustumClusterSizeX = 0;   // +0x1308
    u8 reserved130c[0x1328 - 0x130c] = {};
    s32 viewFrustumClusterSizeY = 0;   // +0x1328
    u8 reserved132c[0x1348 - 0x132c] = {};
    s32 viewFrustumClusterSizeZ = 0;   // +0x1348
    u8 reserved134c[0x1368 - 0x134c] = {};
    s32 viewFrustumClusterNum = 0;   // +0x1368: the clusters' elements
    u8 reserved136c[0x1388 - 0x136c] = {};
    // +0x1388: bit 0: the probes have clusters too (with viewFrustumCluster)
    u8 viewFrustumClusterCubemap = 0;
    u8 reserved1389[0x13a8 - 0x1389] = {};
    u32 viewFrustumClusterCubemapListTypeNum = 0;   // +0x13a8: the probes' (with the next three)
    u8 reserved13ac[0x13c8 - 0x13ac] = {};
    u32 viewFrustumClusterCubemapSizeX = 0;   // +0x13c8
    u8 reserved13cc[0x13e8 - 0x13cc] = {};
    u32 viewFrustumClusterCubemapSizeY = 0;   // +0x13e8
    u8 reserved13ec[0x1408 - 0x13ec] = {};
    u32 viewFrustumClusterCubemapSizeZ = 0;   // +0x1408
    u8 reserved140c[0x1548 - 0x140c] = {};
    u8 forwardSoftEdgeForceBlend = 0;   // +0x1548: the views' flag of that name
    u8 reserved1549[0x1588 - 0x1549] = {};
    u8 waterResolutionHalf = 0;   // +0x1588: != 0: the water keys take the B blocks
    u8 reserved1589[0x15e8 - 0x1589] = {};
    u8 gpuStressAnalyzerEnable = 0;   // +0x15e8: 1: the pipeline's frame override is used
    u8 reserved15e9[0x1c38 - 0x15e9] = {};
    RenderOptionValue depthShadowPolygonOffsets[2] = {};   // +0x1c38: offset and scale; the views' unk4e8 pairs
    u8 reserved1c78[0x1e98 - 0x1c78] = {};
    u8 depthShadowAfterGBuffer = 0;   // +0x1e98: bit 0: the sun shadow is drawn after the opaque pass
    u8 reserved1e99[0x1eb8 - 0x1e99] = {};
    s32 depthShadowDrawTiming = 0;   // +0x1eb8: else where: SunShadowPoint_*
    u8 reserved1ebc[0x1ed8 - 0x1ebc] = {};
    u8 bloomCorrectDepth = 0;   // +0x1ed8: 1: the bloom has no depth after the translucent z pre-pass
    u8 reserved1ed9[0x1ef8 - 0x1ed9] = {};
    u8 dofUseRawDepth = 0;   // +0x1ef8: != 0: the depth of field takes no linear depth
    u8 reserved1ef9[0x1f18 - 0x1ef9] = {};
    // +0x1f18: the size of the color correction's table (the view helper's)
    u32 colorCorrection3dbakeTexwidth = 0;
    u8 reserved1f1c[0x1fb8 - 0x1f1c] = {};
    u8 releaseShadowPrePassAtXlu = 0;   // +0x1fb8: bit 0: the light receiver's texture is kept
    u8 reserved1fb9[0x1fd8 - 0x1fb9] = {};
    u32 modelSceneEnvDataSetNum = 0;   // +0x1fd8: the work item +0x1c8's
    u8 reserved1fdc[0x1ff8 - 0x1fdc] = {};
    s32 envStructSize = 0;   // +0x1ff8: ViewSetup's; the game writes "env_sturct_size"
    u8 reserved1ffc[0x2018 - 0x1ffc] = {};
    s32 envObjDataNum = 0;   // +0x2018: the environment objects the storage blocks hold
    u8 reserved201c[0x2038 - 0x201c] = {};
    u8 envObjDataArrayEnable = 0;   // +0x2038: bit 0: there are such blocks
    u8 reserved2039[0x21f8 - 0x2039] = {};
    s32 modelNum = 0;   // +0x21f8: the queue build's lists
    u8 reserved21fc[0x2218 - 0x21fc] = {};
    s32 modelUnitNum = 0;   // +0x2218: ViewSetup's draw lists
    u8 reserved221c[0x2238 - 0x221c] = {};
    s32 shapeNum = 0;   // +0x2238: the queue build's
    u8 reserved223c[0x2258 - 0x223c] = {};
    s32 occlusionQueryNum = 0;   // +0x2258: the pipeline's object +0x3b70's
    u8 reserved225c[0x3918 - 0x225c] = {};
    EnvFileName sceneMaterialModel;   // +0x3918: the model resource of the scene's material unit
    u8 reserved3928[0x46a0 - 0x3928] = {};
    u32 geometryCullingUnitNum = 0;   // +0x46a0: the geometry culling's memory (with the next)
    u8 reserved46a4[0x46c0 - 0x46a4] = {};
    u32 geometryCullingBufferSize = 0;   // +0x46c0
};
static_assert(NN_OFFSETOF(RenderOptions, envBufferCounts) == 0x48);
static_assert(NN_OFFSETOF(RenderOptions, pEnvFiles) == 0xfa8);
static_assert(NN_OFFSETOF(RenderOptions, viewFrustumClusterCubemapSizeZ) == 0x1408);
static_assert(NN_OFFSETOF(RenderOptions, sceneMaterialModel) == 0x3918);
static_assert(NN_OFFSETOF(RenderOptions, geometryCullingBufferSize) == 0x46c0);
static_assert(NN_OFFSETOF(RenderOptions, viewFrustumCluster) == 0x12c8);
static_assert(NN_OFFSETOF(RenderOptions, viewFrustumClusterNum) == 0x1368);
static_assert(NN_OFFSETOF(RenderOptions, viewFrustumClusterCubemap) == 0x1388);
static_assert(NN_OFFSETOF(RenderOptions, decal) == 0x640);
static_assert(NN_OFFSETOF(RenderOptions, depthShadowAfterGBuffer) == 0x1e98);
static_assert(NN_OFFSETOF(RenderOptions, depthShadowDrawTiming) == 0x1eb8);
static_assert(NN_OFFSETOF(RenderOptions, releaseShadowPrePassAtXlu) == 0x1fb8);
static_assert(NN_OFFSETOF(RenderOptions, xluZPrePass) == 0x8c0);
static_assert(NN_OFFSETOF(RenderOptions, zPrePassSelectableDrawBeforeMat) == 0x11a8);
static_assert(NN_OFFSETOF(RenderOptions, bloomCorrectDepth) == 0x1ed8);
static_assert(NN_OFFSETOF(RenderOptions, dofUseRawDepth) == 0x1ef8);
static_assert(NN_OFFSETOF(RenderOptions, envStructSize) == 0x1ff8);
static_assert(NN_OFFSETOF(RenderOptions, envObjDataArrayEnable) == 0x2038);
static_assert(NN_OFFSETOF(RenderOptions, modelUnitNum) == 0x2218);
static_assert(NN_OFFSETOF(RenderOptions, gBuffer) == 0x5a0);
static_assert(NN_OFFSETOF(RenderOptions, occlusionQuery) == 0x680);
static_assert(NN_OFFSETOF(RenderOptions, zPrePassOcclusionQuery) == 0x6a0);
static_assert(NN_OFFSETOF(RenderOptions, samplesPassedQuery) == 0x6c0);
static_assert(NN_OFFSETOF(RenderOptions, opaAlphamask) == 0x720);
static_assert(NN_OFFSETOF(RenderOptions, xlu) == 0x7e0);
static_assert(NN_OFFSETOF(RenderOptions, xluIndirect) == 0x800);
static_assert(NN_OFFSETOF(RenderOptions, waterResolutionHalf) == 0x1588);
static_assert(NN_OFFSETOF(RenderOptions, gpuStressAnalyzerEnable) == 0x15e8);

/// The render options as the deferred passes read them (the same class as RenderOptions)
struct DeferredOptions {
    u8 reserved000[0x580] = {};
    u8 zPrePass = 0;                              // +0x580: passes 5, 6
    u8 reserved581[0x5a0 - 0x581] = {};
    u8 gBuffer = 0;                               // +0x5a0: given to the soft edge depth
    u8 reserved5a1[0x5c0 - 0x5a1] = {};
    u8 geometryCullingZPrePass = 0;               // +0x5c0: pass 5's flag bit 30 (with the view's)
    u8 reserved5c1[0x620 - 0x5c1] = {};
    u8 forwardSoftEdge = 0;                       // +0x620: 1: passes 0x13, 0x14 read a copy of the depth
    u8 reserved621[0x6e0 - 0x621] = {};
    u8 deferredOpaAlphamask = 0;                  // +0x6e0: passes 0xa..0xc, 0xe
    u8 reserved6e1[0x700 - 0x6e1] = {};
    u8 geometryCullingGBuffer = 0;                // +0x700: pass 7's flag bit 30 (with the view's)
    u8 reserved701[0x740 - 0x701] = {};
    u8 outlineSilhouette = 0;   // +0x740: passes 0x21, 0x22
    u8 reserved741[0x780 - 0x741] = {};
    u8 xluSeal = 0;   // +0x780: pass 8
    u8 reserved781[0x940 - 0x781] = {};
    // +0x940: on: frameFilter.isGamma is 0, else linearLightingEnable's bit 0
    u8 hdr = 0;
    u8 reserved941[0x9a0 - 0x941] = {};
    u8 filterAa = 0;   // +0x9a0: pass 0x20's gate
    u8 reserved9a1[0x9c0 - 0x9a1] = {};
    u8 ndsr = 0;   // +0x9c0: pass 0x20's gate
    u8 reserved9c1[0x10c8 - 0x9c1] = {};
    u8 linearLightingEnable = 0;   // +0x10c8
    u8 reserved10c9[0x10e8 - 0x10c9] = {};
    u8 hizExpandEnable = 0;   // +0x10e8: 1: the linear depth and the depth grid are made here
    u8 reserved10e9[0x1188 - 0x10e9] = {};
    // +0x1188: bit 0: pass 5 is "Model(ZPrePass/Selectable)"; 1: it draws into the occlusion grid too (unless zPower)
    u8 zPrePassSelectable = 0;
    u8 reserved1189[0x11a8 - 0x1189] = {};
    u8 zPrePassSelectableDrawBeforeMat = 0;   // +0x11a8: bit 0
    u8 reserved11a9[0x1288 - 0x11a9] = {};
    // +0x1288: 1: the reduced passes are drawn before the effects, 0: after the scene's layers
    s32 reducedBufferDrawTimingType = 0;
    u8 reserved128c[0x1528 - 0x128c] = {};
    u8 forwardSoftEdgeCopyAndRef = 0;   // +0x1528: bit 0
    u8 reserved1529[0x1568 - 0x1529] = {};
    u8 waterUpdateNldFull = 0;   // +0x1568: bit 0
    u8 reserved1569[0x1588 - 0x1569] = {};
    u8 waterResolutionHalf = 0;   // +0x1588
    u8 reserved1589[0x15a8 - 0x1589] = {};
    u8 waterDrawBackReducedLinearDepth = 0;   // +0x15a8
    u8 reserved15a9[0x15c8 - 0x15a9] = {};
    u8 waterDrawBackReducedRawDepth = 0;   // +0x15c8
};
static_assert(NN_OFFSETOF(DeferredOptions, zPrePass) == 0x580);
static_assert(NN_OFFSETOF(DeferredOptions, geometryCullingZPrePass) == 0x5c0);
static_assert(NN_OFFSETOF(DeferredOptions, deferredOpaAlphamask) == 0x6e0);
static_assert(NN_OFFSETOF(DeferredOptions, geometryCullingGBuffer) == 0x700);
static_assert(NN_OFFSETOF(DeferredOptions, outlineSilhouette) == 0x740);
static_assert(NN_OFFSETOF(DeferredOptions, hdr) == 0x940);
static_assert(NN_OFFSETOF(DeferredOptions, filterAa) == 0x9a0);
static_assert(NN_OFFSETOF(DeferredOptions, ndsr) == 0x9c0);
static_assert(NN_OFFSETOF(DeferredOptions, linearLightingEnable) == 0x10c8);
static_assert(NN_OFFSETOF(DeferredOptions, forwardSoftEdge) == 0x620);
static_assert(NN_OFFSETOF(DeferredOptions, zPrePassSelectable) == 0x1188);
static_assert(NN_OFFSETOF(DeferredOptions, zPrePassSelectableDrawBeforeMat) == 0x11a8);
static_assert(NN_OFFSETOF(DeferredOptions, waterUpdateNldFull) == 0x1568);
static_assert(NN_OFFSETOF(DeferredOptions, waterResolutionHalf) == 0x1588);
static_assert(NN_OFFSETOF(DeferredOptions, waterDrawBackReducedRawDepth) == 0x15c8);

/// The render options as the probes' part reads them
struct ProbeOptions {
    u8 reserved000[0x480] = {};
    u8 lightMap = 0;   // +0x480: 1: the view phases' object +0x3108 update
    u8 reserved481[0x540 - 0x481] = {};
    u8 envCubeMap = 0;   // +0x540: the probe set's job cut
    u8 reserved541[0x560 - 0x541] = {};
    u8 reflection = 0;   // +0x560: passes 0xf, 0x11
    u8 reserved561[0x5e0 - 0x561] = {};
    u8 lightPrePass = 0;                          // +0x5e0: 1: the view phases' object +0x3100 update
};
static_assert(NN_OFFSETOF(ProbeOptions, envCubeMap) == 0x540);
static_assert(NN_OFFSETOF(ProbeOptions, reflection) == 0x560);
static_assert(NN_OFFSETOF(ProbeOptions, lightMap) == 0x480);
static_assert(NN_OFFSETOF(ProbeOptions, lightPrePass) == 0x5e0);

/// Pass 0x20's view gate
struct ToneMappingGate {
    u8 enable = 0;                                // +0x0: 1: on
    u8 reserved1[3] = {};
    u32 viewMask = 0;                             // +0x4: bit view slot
};
static_assert(NN_OFFSETOF(ToneMappingGate, viewMask) == 0x4);

/// A texture of a view's shading record
struct ShadingTexture {
    void* pTexture = nullptr;                     // +0x000: a dynamic texture (null: none)
    agl::TextureSamplerData sampler;              // +0x008
    u8 reserved100[0x208 - 0x100] = {};
};
static_assert(sizeof(ShadingTexture) == 0x208);
constexpr s32 ShadingTextureCount = 6;

/// ShadingRecord::flags
enum class ShadingRecordFlag : u8 {
    None = 0,
    NoVolumeMask = 1u << 0,                       // the volume mask and the ambient occlusion are not drawn
};
NN_UTIL_ENUM_FLAGS(ShadingRecordFlag)

/// ShadingRecord::flags0
enum class ShadingRecordTexture : u8 {
    None = 0,
    XluTarget = 1u << 2,                          // the blended models have a target of their own before the shading
};
NN_UTIL_ENUM_FLAGS(ShadingRecordTexture)

/// A view's record of the shading set (0xec8 bytes)
struct ShadingRecord {
    ShadingRecordTexture flags0 = ShadingRecordTexture::None;  // +0x000
    ShadingRecordFlag flags = ShadingRecordFlag::None;  // +0x001
    u8 channels[10] = {};                         // +0x002: the pre-deferred keys' channel bytes
    u8 reserved00c[4] = {};
    agl::RenderBuffer target;                     // +0x010: what the shading is drawn into
    u8 reservedTarget[0x180 - 0x10 - sizeof(agl::RenderBuffer)] = {};
    agl::RenderTargetDepth materialIdTarget;      // +0x180: shows the material ID depth (BindPreDeferred)
    LightPrePass* pLightPrePass = nullptr;        // +0x288: its view ended with texture 0 (null: none)
    u8 lightPrePassSlot = 0;                      // +0x290: the view slot of it
    u8 reserved291[3] = {};
    u32 queueWord = 0;                            // +0x294: the pre-deferred keys' queueIndex (with bit 32); a nibble
                                                  // a texture's (its set's keySlot)
    ShadingTexture textures[ShadingTextureCount];   // +0x298: flags0 bit k: texture k is held (2: the blended
                                                    // models' target)
};
static_assert(NN_OFFSETOF(ShadingRecord, channels) == 0x2);
static_assert(NN_OFFSETOF(ShadingRecord, target) == 0x10);
static_assert(NN_OFFSETOF(ShadingRecord, materialIdTarget) == 0x180);
static_assert(NN_OFFSETOF(ShadingRecord, queueWord) == 0x294);
static_assert(NN_OFFSETOF(ShadingRecord, pLightPrePass) == 0x288);
static_assert(NN_OFFSETOF(ShadingRecord, textures) == 0x298);
static_assert(sizeof(ShadingRecord) == 0xec8);

/// ShadingSet::flags
enum class ShadingSetFlag : u8 {
    None = 0,
    PreDeferred = 1u << 1,   // passes 0xa..0xc
};
NN_UTIL_ENUM_FLAGS(ShadingSetFlag)

/// The shading set
struct ShadingSet {
    u8 reserved00[8] = {};
    ShadingSetFlag flags = ShadingSetFlag::None;  // +0x08
    u8 reserved09[7] = {};
    /// How a record's texture of the same index is kept (where these entries start is a guess: only +0x14 and +0x15
    /// are read)
    struct TextureOptions {
        u8 reserved00[0x14] = {};
        u8 keySlot = 0;                           // +0x14: low three bits: the record's queueWord nibble it holds
        u8 flags = 0;                             // +0x15: bit 1: given back at the view's shading end
        u8 reserved16[2] = {};
    };
    static_assert(sizeof(TextureOptions) == 0x18);

    u32 recordCount = 0;                          // +0x10: a view slot at or past it uses record 0
    u8 reserved14[4] = {};
    ShadingRecord* pRecords = nullptr;            // +0x18
    TextureOptions textureOptions[ShadingTextureCount];   // +0x20

    ShadingRecord& GetRecord(u32 viewSlot) const { return pRecords[viewSlot < recordCount ? viewSlot : 0]; }
    bool IsPreDeferred() const { return NN_UTIL_HAS_ANY(flags, ShadingSetFlag::PreDeferred); }   // (pass_shading_set_flag)
    /// The view's record's target begun, with its whole area as the viewport
    void Bind(agl::DrawHolder& holder, u32 viewSlot) const;
    /// The record's texture is given back (texture 0: the light pre-pass's view ended too), its nibble of the queue
    /// word cleared (atEnd: only a texture given back at the shading end)
    void FreeTexture(u32 viewSlot, u32 index, bool atEnd);
    /// The view's table shows the record's textures while the shading is drawn (put back first)
    void ShowTextures(RmViewRecord& view) const;
    /// The view's table is given back what it showed before ShowTextures
    void RestoreTextures(RmViewRecord& view) const;
};
static_assert(NN_OFFSETOF(ShadingSet, textureOptions) == 0x20);
static_assert(NN_OFFSETOF(ShadingSet, flags) == 0x08);
static_assert(NN_OFFSETOF(ShadingSet, recordCount) == 0x10);
static_assert(NN_OFFSETOF(ShadingSet, pRecords) == 0x18);

/// A view's record of the reflection target
struct ReflectionRecord {
    void* pTexture = nullptr;                     // +0x000: a dynamic texture
    agl::TextureSamplerData texture;              // +0x008: the reflection's sampler
    u8 reserved100[0x30] = {};
    sead::Frustum frustum;                        // +0x130
};
static_assert(NN_OFFSETOF(ReflectionRecord, frustum) == 0x130);
static_assert(sizeof(ReflectionRecord) == 0x3a0);

/// ReflectionTarget::sizeFlags
enum class ReflectionTargetFlag : u32 {
    None = 0,
    MultipleOf8 = 1u << 0,                        // the target's size
};
NN_UTIL_ENUM_FLAGS(ReflectionTargetFlag)

/// The reflection target (passes 0xf..0x12)
struct ReflectionTarget {
    u8 reserved000[0x1c0] = {};
    u32 recordCount = 0;                          // +0x1c0: a view slot at or past it uses record 0
    u8 reserved1c4[4] = {};
    ReflectionRecord* pRecords = nullptr;         // +0x1c8
    ReflectionTargetFlag sizeFlags = ReflectionTargetFlag::None;  // +0x1d0

    /// The view's reflection texture is given back
    GUEST_REPLACE(reflection_view_end) void EndView(u32 viewSlot);
    u8 reserved1d4[0x248 - 0x1d4] = {};
    f32 fadeEnd = 0.0f;                           // +0x248: where the reflection is gone, and where it is whole (guesses)
    u8 reserved24c[0x268 - 0x24c] = {};
    f32 fadeStart = 0.0f;                         // +0x268
    u8 reserved26c[0x288 - 0x26c] = {};
    u32 blurAxes = 0;                             // +0x288: BlurAxes_*
    u8 reserved28c[0x2a8 - 0x28c] = {};
    s32 blurCount = 0;                            // +0x2a8
    u8 reserved2ac[0x2c8 - 0x2ac] = {};
    f32 blurWidth[2] = {};                        // +0x2c8: in texels
    u8 reserved2d0[0x2e8 - 0x2d0] = {};
    s32 formatIndex = 0;                          // +0x2e8
    u8 reserved2ec[0x308 - 0x2ec] = {};
    f32 clearColor[3] = {};                       // +0x308
    u8 reserved314[0x330 - 0x314] = {};
    f32 scaleX = 0.0f;                            // +0x330: the reflection keys' scissor scale
    f32 scaleY = 0.0f;                            // +0x334

    static constexpr u32 BlurAxes_AlternateFrom = 2;   // below: y alone; this: x, y in turn; above: x alone
};
static_assert(NN_OFFSETOF(ReflectionTarget, fadeEnd) == 0x248);
static_assert(NN_OFFSETOF(ReflectionTarget, blurAxes) == 0x288);
static_assert(NN_OFFSETOF(ReflectionTarget, blurWidth) == 0x2c8);
static_assert(NN_OFFSETOF(ReflectionTarget, clearColor) == 0x308);
static_assert(NN_OFFSETOF(ReflectionTarget, pRecords) == 0x1c8);
static_assert(NN_OFFSETOF(ReflectionTarget, formatIndex) == 0x2e8);
static_assert(NN_OFFSETOF(ReflectionTarget, scaleX) == 0x330);

/// The reflection target's format (pass_reflection_channels)
u32 GetReflectionTargetFormat(const ReflectionTarget& target);

class RenderPipeline;

/// RenderPipelineListener::jobFlags
enum class ListenerJobFlag : u8 {
    None = 0,
    Notify = 1u << 0,   // the core's handlers are told of each job
};
NN_UTIL_ENUM_FLAGS(ListenerJobFlag)

/// The pipeline's listener: told when a view's passes are created, and given the view phases' listener jobs
struct GUEST_CLASS(vt_render_pipeline_listener) RenderPipelineListener {
    static constexpr u32 Event_FrameBegin = 0;
    static constexpr u32 Event_ViewBegin = 0;
    static constexpr u32 Event_BiasesSet = 1;
    static constexpr u32 Event_ViewPassesCreated = 3;

    // The game's object (the 3D layer's hooks, its slots lyr_hook_*): its slots called through the boundary, as the game
    // calls them

    /// A frame's job `index` (+0x30): by default (lyr_hook_30_gpu_timing), with ListenerJobFlag::Notify, the core's handlers told
    GUEST_VIRTUAL_DEFAULT(0x30, lyr_hook_30_gpu_timing, OnFrameJobOwn) void OnFrameJob(u32 stage, RenderPipeline& pipeline,
                                                                                       s32 index);
    void OnFrameJobOwn(u32 stage, RenderPipeline& pipeline, s32 index) {
        if (NN_UTIL_HAS_ANY(jobFlags, ListenerJobFlag::Notify)) NotifyFrameJob(stage, pipeline, index);
    }
    /// A view phase's listener job `index` (0..0x1f) (+0x38): by default (lyr_hook_38), with ListenerJobFlag::Notify, the core's
    /// handlers told
    GUEST_VIRTUAL_DEFAULT(0x38, lyr_hook_38, OnViewJobOwn) void OnViewJob(u32 stage, RenderPipeline& pipeline,
                                                                          RmViewRecord& view, u32 index);
    void OnViewJobOwn(u32 stage, RenderPipeline& pipeline, RmViewRecord& view, u32 index) {
        if (NN_UTIL_HAS_ANY(jobFlags, ListenerJobFlag::Notify)) NotifyViewJob(stage, pipeline, view, index);
    }
    GUEST_VIRTUAL(0x40) void OnFrameEvent(u32 event, RenderPipeline& pipeline);
    GUEST_VIRTUAL(0x48) void OnViewEvent(u32 event, RenderPipeline& pipeline, RmViewRecord& view);
    GUEST_VIRTUAL(0x90) void OnItemsChanged(RenderPipeline& pipeline);

    void NotifyViewJob(u32 stage, RenderPipeline& pipeline, RmViewRecord& view, u32 index);
    void NotifyFrameJob(u32 stage, RenderPipeline& pipeline, s32 index);

    const void* pVtable = nullptr;
    u8 reserved08[0x60] = {};
    u32 id = 0;                   // +0x68
    u8 reserved6c[4] = {};
    ListenerJobFlag jobFlags = ListenerJobFlag::None;   // +0x70
};
static_assert(NN_OFFSETOF(RenderPipelineListener, id) == 0x68);
static_assert(NN_OFFSETOF(RenderPipelineListener, jobFlags) == 0x70);

/// The view's vfx emitter group query (not ported)
bool HasVfxEmitterGroup(const RmViewRecord& view, u32 group);

struct ModelGroup;
struct ModelGroupNode;
struct ModelUnit;
struct SetupAllocContext;
struct PipelineBuildArgs;

/// A slot of the pipeline's own shapes (as a model unit; 0x40 bytes)
struct PipelineShapeSlot {
    u8 reserved00[0x1e] = {};
    u16 flags1e = 0;                              // +0x1e
    u8 reserved20[0x10] = {};
    const char* pName = nullptr;                  // +0x30
    u32 flags38 = 0;                              // +0x38
    u8 reserved3c[4] = {};
};
static_assert(sizeof(PipelineShapeSlot) == 0x40);

/// The block that stands for the environment objects' without one (a word of the graphics system; not ported)
const agl::ShaderStorageBlock* GetDefaultEnvObjectBlock();

/// The pipeline's own set of materials (a PassMaterialSet): its first one's state
struct PipelineObject38 {
    /// The start of a MaterialSetEntry
    struct Material {
        static constexpr u32 StateZPrePassSelectable = 1u << 13;   // on with zPrePass and zPrePassSelectable

        u32 state = 0;   // +0x0
        u32 flags = 0;   // +0x4: MaterialFlag
    };

    u8 reserved00[8] = {};
    Material* pMaterials = nullptr;   // +0x08
    u8 reserved10[0x11] = {};
    u8 flags = 0;        // +0x21: MaterialSetRebuildFlag

    void SetState(bool isOn);
};
static_assert(NN_OFFSETOF(PipelineObject38, flags) == 0x21);

struct PipelineObject3300;

/// A list the threads append to
struct PipelineRequestList {
    s32 count = 0;       // past the capacity: the requests that were not listed
    s32 capacity = 0;
    PipelineObject3300** ppItems = nullptr;
};

/// PipelineRequestQueue::flags
enum class PipelineRequestQueueFlag : u8 {
    None = 0,
    TakesGroups = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(PipelineRequestQueueFlag)

/// The lists of PipelineObject3300's requests
struct PipelineRequestQueue {
    u8 reserved0000[0x3200] = {};
    PipelineRequestQueueFlag flags = PipelineRequestQueueFlag::None;  // +0x3200
    u8 reserved3201[0x3f] = {};
    PipelineRequestList lists[2];                             // +0x3240: by headKind (the number of lists is not known)
};
static_assert(NN_OFFSETOF(PipelineRequestQueue, lists) == 0x3240);

/// PipelineObject3300::frameFlags
enum class PipelineObject3300Flag : u8 {
    None = 0,
    Off = 1u << 0,
    Listed = 1u << 1,                       // in the pipeline's list, until its update
};
NN_UTIL_ENUM_FLAGS(PipelineObject3300Flag)

/// A model group (ModelGroup) as its pipeline sees it: it asks for its work once
struct PipelineObject3300 {
    u8 reserved000[0x20] = {};
    s32 headCount = 0;                      // +0x20: >= 1: it has work
    u8 reserved024[0x3c] = {};
    PipelineRequestQueue* pQueue = nullptr; // +0x60
    u8 reserved068[0x1d9] = {};
    PipelineObject3300Flag frameFlags = PipelineObject3300Flag::None;  // +0x241
    u8 reserved242[8] = {};
    u8 headKind = 0;                        // +0x24a

    void Request();
};
static_assert(NN_OFFSETOF(PipelineObject3300, frameFlags) == 0x241);
static_assert(NN_OFFSETOF(PipelineObject3300, headKind) == 0x24a);

/// The pipeline's object +0x3b68: a camera (meaning U)
struct PipelineObject3b68 {
    u8 reserved00[0x48] = {};
    RenderQueue* pQueues[2] = {};           // +0x48: the queue sets' first two queues
    u8 reserved58[0x10] = {};
    nn::util::MatrixRowMajor4x3f view;      // +0x68
    u8 reserved98[0x30] = {};
    sead::PerspectiveProjection projection; // +0xc8
};
static_assert(NN_OFFSETOF(PipelineObject3b68, projection) == 0xc8);

/// The engine's updates of the objects +0x32f8 and +0x3b68 (not ported)
void UpdateObject32f8(void* pObject);
void UpdateObject3b68(PipelineObject3b68& object);

/// The argument of the pipeline's views update
struct RenderViewUpdateArg {
    u32 coreIndex = 0;
    u32 jobCount = 0;             // +0x04: the jobs the thread took
    u8 unk08 = 0;
};

/// One render job: a range of a queue's records drawn for a pass by its key (0x28 bytes)
struct RenderJobEntry {
    const void* pPass = nullptr;                  // +0x00: the pass (a view element or a probe set's pass)
    RenderQueue* pQueue = nullptr;                // +0x08
    const RenderPassKey* pKey = nullptr;         // +0x10
    JobQueueRange range;                          // +0x18
    u32 hint = 0;                                 // +0x20: the cost hint (ShadowJobHintMode); read only by the
                                                  // schedulers' sort of the pointer list
    u32 reserved24 = 0;
};
static_assert(NN_OFFSETOF(RenderJobEntry, range) == 0x18);
static_assert(NN_OFFSETOF(RenderJobEntry, hint) == 0x20);
static_assert(sizeof(RenderJobEntry) == 0x28);

/// The render options as the item renderer reads them
struct ViewItemOptions {
    u8 reserved000[0x600] = {};
    u8 shadowPrePass = 0;                         // +0x600: 1: the light receiver's items are drawn too
    u8 reserved601[0x640 - 0x601] = {};
    u8 decal = 0;                                 // +0x640: 1: the decal are on
    u8 reserved641[0x7a0 - 0x641] = {};
    u8 volumeMask = 0;                            // +0x7a0: 1
    u8 reserved7a1[0x860 - 0x7a1] = {};
    u8 radialBlur = 0;                            // +0x860: 1
    u8 reserved861[0x900 - 0x861] = {};
    u8 occludedEffect = 0;                        // +0x900: 1: on
    u8 reserved901[0x1788 - 0x901] = {};
    u8 useDecalAo = 0;                            // +0x1788: 1: their ambient occlusion too
    u8 reserved1789[0x18a8 - 0x1789] = {};
    u8 useDecalTrail = 0;                         // +0x18a8: 1: the decal trails, drawn with the translucent models
};
static_assert(NN_OFFSETOF(ViewItemOptions, shadowPrePass) == 0x600);
static_assert(NN_OFFSETOF(ViewItemOptions, decal) == 0x640);
static_assert(NN_OFFSETOF(ViewItemOptions, occludedEffect) == 0x900);
static_assert(NN_OFFSETOF(ViewItemOptions, volumeMask) == 0x7a0);
static_assert(NN_OFFSETOF(ViewItemOptions, radialBlur) == 0x860);
static_assert(NN_OFFSETOF(ViewItemOptions, useDecalAo) == 0x1788);
static_assert(NN_OFFSETOF(ViewItemOptions, useDecalTrail) == 0x18a8);

/// The view items of the item renderer (each updated per view in the view phases)
struct ViewItemSet {
    u8 reserved0000[0xbd8] = {};
    s32 itemCount = 0;                            // +0xbd8
    u8 reserved0bdc[4] = {};
    void* const* ppItems = nullptr;               // +0xbe0
    u8 reserved0be8[0x2468 - 0xbe8] = {};
    u32 enable = 0;                               // +0x2468: != 0: on
    u32 mode = 0;                                 // +0x246c: 2 or above 3: on
};
static_assert(NN_OFFSETOF(ViewItemSet, itemCount) == 0xbd8);
static_assert(NN_OFFSETOF(ViewItemSet, ppItems) == 0xbe0);
static_assert(NN_OFFSETOF(ViewItemSet, enable) == 0x2468);
static_assert(NN_OFFSETOF(ViewItemSet, mode) == 0x246c);

/// The pipeline's item renderer (embedded at +0x1a98)
struct RadialBlur;   // gsys_RadialBlur.h
struct MotionBlur;   // gsys_MotionBlur.h

struct VolumeMask;   // gsys_VolumeMask.h

struct DecalAo;   // gsys_DecalAo.h

/// What the decals are drawn with
struct DecalRenderer {
    /// A view's
    struct Record {
        agl::TextureSamplerData depth;            // +0x000: the depth they lie on
        u8 reserved0f8[0x478 - 0x0f8] = {};
    };
    static_assert(sizeof(Record) == 0x478);

    u8 reserved000[0x1c0] = {};
    u32 recordCount = 0;                          // +0x1c0: a view at or past it: record 0
    u8 reserved1c4[4] = {};
    Record* pRecords = nullptr;                   // +0x1c8
    u8 reserved1d0[0x248 - 0x1d0] = {};
    u8 isOn = 0;                                  // +0x248: 1
    u8 reserved249[0x268 - 0x249] = {};
    u32 level = 0;                                // +0x268: 1: into the half size depth
};
static_assert(NN_OFFSETOF(DecalRenderer, recordCount) == 0x1c0);
static_assert(NN_OFFSETOF(DecalRenderer, pRecords) == 0x1c8);
static_assert(NN_OFFSETOF(DecalRenderer, isOn) == 0x248);
static_assert(NN_OFFSETOF(DecalRenderer, level) == 0x268);

/// A decal of the translucent models' (an object of the game's: its class is not known, no vtable of the image is named,
/// so nothing checks the slot)
struct GUEST_CLASS() XluDecalItem {
    /// Drawn into the view, on the depth (the depth target, its sampler, the depth level: 1 the half size one), the
    /// sampler's table slot (-1: none), the job's handles, and whether the decals read the linear depth (on the stack:
    /// the game's per item draw stores it there before its tail call of +0x10)
    GUEST_VIRTUAL(0x10) void Draw(agl::DrawHolder& holder, u32 view, agl::RenderTargetDepth* pDepthTarget, agl::TextureSamplerData* pDepth,
                                  u32 level, s32 handle, u64 handles, bool readsLinear);
};

/// XluDecals::flags
enum class XluDecalsFlag : u32 {
    None = 0,
    Off = 1u << 1,
    LinearDepth = 1u << 30,                       // they read the linear depth, else the raw one
};
NN_UTIL_ENUM_FLAGS(XluDecalsFlag)

/// The decals drawn among the translucent models
struct XluDecals {
    u8 reserved000[0x1d0] = {};
    XluDecalsFlag flags = XluDecalsFlag::None;    // +0x1d0
    u8 reserved1d4[0x208 - 0x1d4] = {};
    s32 count = 0;                                // +0x208
    u8 reserved20c[4] = {};
    XluDecalItem* const* ppItems = nullptr;       // +0x210: objects of the game
};
static_assert(NN_OFFSETOF(XluDecals, flags) == 0x1d0);
static_assert(NN_OFFSETOF(XluDecals, count) == 0x208);
static_assert(NN_OFFSETOF(XluDecals, ppItems) == 0x210);

struct ViewItemRenderer {
    u8 reserved00[8] = {};
    const ViewItemOptions* pOptions = nullptr;    // +0x08
    u8 reserved10[0x48] = {};
    const ViewItemSet* pItems = nullptr;          // +0x58 (null: none)
    RadialBlur* pRadialBlur = nullptr;            // +0x60 (null: none)
    DecalRenderer* pDecalRenderer = nullptr;      // +0x68 (null: none)
    u8 reserved70[8] = {};
    const XluDecals* pDecalTrails = nullptr;      // +0x78 (null: none)
    DecalAo* pDecals = nullptr;                   // +0x80 (null: none)
    u8 reserved88[8] = {};
    VolumeMask* pVolumeMask = nullptr;            // +0x90: the volume mask (null: none)
    f32 frameStep = 0.0f;                         // +0x98: the pipeline's clockStep
    u8 reserved9c[0xc8 - 0x9c] = {};

    /// The view's item update (the view phase 7; not ported)
    void UpdateView(RmViewRecord& view);
    /// The decals among the translucent models (f_8067bf20); in a job with its state
    void DrawXluDecals(agl::DrawHolder& holder, u32 view, RenderPassConfig& config, const JobContext* pJob) const;
};
static_assert(NN_OFFSETOF(ViewItemRenderer, pDecalTrails) == 0x78);
static_assert(NN_OFFSETOF(ViewItemRenderer, pOptions) == 0x08);
static_assert(NN_OFFSETOF(ViewItemRenderer, pItems) == 0x58);
static_assert(NN_OFFSETOF(ViewItemRenderer, pDecals) == 0x80);
static_assert(NN_OFFSETOF(ViewItemRenderer, pRadialBlur) == 0x60);
static_assert(NN_OFFSETOF(ViewItemRenderer, pVolumeMask) == 0x90);
static_assert(sizeof(ViewItemRenderer) == 0xc8);

struct PipelineObject3308 {
    u8 reserved00[0x14] = {};
    u16 frame = 0;   // +0x14: counts up
};

/// The render options as the post effects read them
struct ViewHelperOptions {
    u8 reserved000[0x880] = {};
    u8 motionBlur = 0;                            // +0x880: 1
    u8 reserved881[0x8a0 - 0x881] = {};
    u8 dof = 0;      // +0x8a0: 1
    u8 reserved8a1[0x920 - 0x8a1] = {};
    u8 autoExposure = 0;  // +0x920: 1: the object +0x78 draws
    u8 reserved921[0x940 - 0x921] = {};
    u8 hdr = 0;                                   // +0x940: 1
    u8 reserved941[0x960 - 0x941] = {};
    u8 colorCorrection = 0;                       // +0x960: 1
};
static_assert(NN_OFFSETOF(ViewHelperOptions, motionBlur) == 0x880);
static_assert(NN_OFFSETOF(ViewHelperOptions, autoExposure) == 0x920);
static_assert(NN_OFFSETOF(ViewHelperOptions, hdr) == 0x940);
static_assert(NN_OFFSETOF(ViewHelperOptions, colorCorrection) == 0x960);

/// The post object's view textures are given back, the ten of the view (the second slot is not read)
GUEST_REPLACE(post60_view_end) void EndPost60View(EnvPost1a48& post, u32 viewSlot, u32 unused);

/// RenderViewHelper::flags58
enum class RenderViewHelperFlag : u8 {
    None = 0,
    NoHdr = 1u << 0,
    KeepsBloom = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(RenderViewHelperFlag)

struct RenderViewHelper {
    u8 reserved00[8] = {};
    const ViewHelperOptions* pOptions = nullptr;  // +0x08
    u8 reserved10[0x54 - 0x10] = {};
    u8 noHdrOutput = 0;                           // +0x54: bit 0: hdrOutput is not used
    u8 reserved55[3] = {};
    RenderViewHelperFlag flags58 = RenderViewHelperFlag::None;  // +0x58
    u8 reserved59[7] = {};
    EnvPost1a48* pBloom = nullptr;                // +0x60: null: none
    MotionBlur* pMotionBlur = nullptr;      // +0x68: null: none
    EnvA58* pDof = nullptr;                       // +0x70: null: none
    void* pAutoExposure = nullptr;                // +0x78: null: none
    agl::OutputObject* pColorCorrection = nullptr;  // +0x80: null: none
    void* pHdr = nullptr;                   // +0x88: null: none
    void* hdrOutput[4] = {};                // +0x90: an object of the game's, its functions first


    /// The view phase 9's update with the pipeline's flag (not ported)
    void UpdateView(RmViewRecord& view, u32 flag);
};
static_assert(sizeof(RenderViewHelper) == 0xb0);
static_assert(NN_OFFSETOF(RenderViewHelper, pOptions) == 0x08);
static_assert(NN_OFFSETOF(RenderViewHelper, flags58) == 0x58);
static_assert(NN_OFFSETOF(RenderViewHelper, pColorCorrection) == 0x80);
static_assert(NN_OFFSETOF(RenderViewHelper, hdrOutput) == 0x90);
static_assert(NN_OFFSETOF(RenderViewHelper, pMotionBlur) == 0x68);
static_assert(NN_OFFSETOF(RenderViewHelper, pAutoExposure) == 0x78);

/// A claim counter of the view phases (8 bytes; [L+0x3c48] by view slot)
struct ViewPhaseClaim {
    u32 phase = 0;                                // +0x0: the view phases' next index (atomic add)
    u32 work = 0;                                 // +0x4: the view work's next index (atomic add)
};
static_assert(sizeof(ViewPhaseClaim) == 8);

/// A work item the pipeline runs for each view (an engine class; the base item's functions do nothing)
struct GUEST_CLASS(vt_view_work_item_a, vt_view_work_item_b, vt_view_work_item_c, vt_view_work_item_d,
                   vt_view_work_item_e, vt_view_work_item_f) ViewWorkItem {
    const void* pVtable = nullptr;
    const RenderOptions* pOptions = nullptr;   // +0x08
    u8 reserved10[4] = {};
    u32 changeCount = 0;   // +0x14: counted up when its settings change

    /// Its making (the build's last step)
    GUEST_VIRTUAL(0x10) void Create(RenderPassConfig* pConfig, SetupAllocContext* pContext);

    /// A view's phases begin
    GUEST_VIRTUAL(0x28) void BeginView(RmViewRecord& view);
    /// The item's work for a view (a thread's share)
    GUEST_VIRTUAL(0x38) void RunView(RmViewRecord& view);
    /// The view's camera written into what the item keeps of it
    GUEST_VIRTUAL(0x48) void WriteCamera(RmViewRecord& view);
    /// The pipeline's items changed
    GUEST_VIRTUAL(0x60) void OnItemsChanged(RenderPipeline& pipeline);
};
static_assert(NN_OFFSETOF(ViewWorkItem, changeCount) == 0x14);

/// The frame counter the views' blocks take (a word of the graphics system; not ported)
u32 GetViewFrameCounter();

/// The view phases' engine calls (not ported): an item's view update, the objects +0x3100 / +0x3108 / +0x3b70 of
/// the pipeline (with the view's camera: the camera, its blocks +0x1a8 / +0x248 and its words +0x228..+0x234)
void UpdateViewItem(void* pItem, u8 viewSlot, const RenderViewCamera* pCamera,
                    const nn::util::MatrixRowMajor4x4f& projection, const nn::util::Float2& offset, f32 nearZ, f32 farZ,
                    f32 fovy, f32 aspect);
void UpdateObject3100(void* pObject, u8 viewSlot, const RenderViewCamera* pCamera,
                      const nn::util::MatrixRowMajor4x4f& projection, const nn::util::Float2& offset, f32 nearZ,
                      f32 farZ, f32 fovy, f32 aspect);
void UpdateObject3b70(void* pObject, u8 viewSlot, const RenderViewCamera* pCamera,
                      const nn::util::MatrixRowMajor4x4f& projection);
void UpdateObject3108(void* pObject);

/// A frame override's entry (0x588 bytes)
struct FrameOverrideEntry {
    u8 reserved000[0x48] = {};
    f32 toneGateValue = 0.0f;                     // +0x048
    u8 reserved04c[0x588 - 0x4c] = {};
};
static_assert(NN_OFFSETOF(FrameOverrideEntry, toneGateValue) == 0x48);
static_assert(sizeof(FrameOverrideEntry) == 0x588);

/// FrameOverride::valueFlags: which of the entry's values are used
enum class FrameOverrideValue : u32 {
    None = 0,
    ToneGate = 1u << 1,   // toneGateValue
};
NN_UTIL_ENUM_FLAGS(FrameOverrideValue)

/// FrameOverride::flags
enum class FrameOverrideFlag : u8 {
    None = 0,
    On = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(FrameOverrideFlag)

/// An object that gives the frame's first step its override of the tone settings
struct FrameOverride {
    u8 reserved00[8] = {};
    u32 entryCount = 0;                           // +0x08
    u8 reserved0c[4] = {};
    const FrameOverrideEntry* pEntries = nullptr; // +0x10
    u32 entryIndex = 0;                           // +0x18: at or past entryCount: entry 0
    FrameOverrideFlag flags = FrameOverrideFlag::None;  // +0x1c
    u8 reserved1d[3] = {};
    FrameOverrideValue valueFlags = FrameOverrideValue::None;   // +0x20

    bool HasToneGateValue() const { return NN_UTIL_HAS_ANY(flags, FrameOverrideFlag::On) && NN_UTIL_HAS_ANY(valueFlags, FrameOverrideValue::ToneGate); }
    const FrameOverrideEntry& GetEntry() const { return pEntries[entryIndex < entryCount ? entryIndex : 0u]; }
};
static_assert(NN_OFFSETOF(FrameOverride, pEntries) == 0x10);
static_assert(NN_OFFSETOF(FrameOverride, flags) == 0x1c);
static_assert(NN_OFFSETOF(FrameOverride, valueFlags) == 0x20);

/// A view's turn in the views' alternation (0x278 bytes): with a period, the view has its turn every period-th frame
struct ViewTurn {
    static constexpr s8 NoPhase = -1;
    static constexpr u8 State_EveryFrame = 0;
    static constexpr u8 State_Skipped = 1;
    static constexpr u8 State_Turn = 2;           // its turn, or it has nothing from an earlier turn

    void* pPrevious = nullptr;                    // +0x000: what an earlier turn left, a dynamic texture (null: nothing)
    agl::TextureSamplerData sampler;              // +0x008
    agl::RenderBuffer buffer;                     // +0x100
    agl::TargetData target;                       // +0x168: its color target
    u8 state = 0;                                 // +0x270: State_*
    s8 phase = 0;                                 // +0x271: the turn's frame in the period (NoPhase: every frame)
    u8 reserved272[6] = {};
};
static_assert(NN_OFFSETOF(ViewTurn, buffer) == 0x100);
static_assert(NN_OFFSETOF(ViewTurn, state) == 0x270);
static_assert(NN_OFFSETOF(ViewTurn, phase) == 0x271);
static_assert(sizeof(ViewTurn) == 0x278);

/// The frame filter's settings (agl::FilterAA's parameters of those names) that are kept while the pass config forces
/// its own
struct FrameFilterSettings {
    u32 preset = 0;           // +0x00
    s32 quality = 0;          // +0x04
    f32 subpixel = 0.0f;      // +0x08
    u32 maxSpan = 0;          // +0x0c
    f32 spanMultiply = 0.0f;  // +0x10
    f32 spanMinimum = 0.0f;   // +0x14
    u8 reprojects = 0;        // +0x18
    u8 reserved19[3] = {};
    f32 reprojectScale = 0.0f;   // +0x1c
    u32 depthMode = 0;        // +0x20
    f32 depthValue = 0.0f;    // +0x24
};
static_assert(sizeof(FrameFilterSettings) == 0x28);

/// ViewWorkEndD8::flags
enum class ViewWorkEndD8Flag : u8 {
    None = 0,
    On = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(ViewWorkEndD8Flag)

/// Reads a grid of values the GPU wrote back, and turns the blocks to their next copy
struct ViewWorkEndD8 {
    static constexpr s32 Kind_Angle = 3;   // the values are angles: told in parts of a turn

    struct View {
        agl::UniformBlock block;             // +0x000
        agl::UniformBlock readback;          // +0x088: in memory the CPU reads
        u8 reserved110[0x208] = {};
        s32 stride = 0;                      // +0x318: of pValues
        u8 pad31c[4] = {};
        f32* pValues = nullptr;              // +0x320
    };
    static_assert(sizeof(View) == 0x328);

    static constexpr s32 Mode_Off = 0;
    static constexpr s32 Mode_Matrix = 2;
    static constexpr s32 Mode_Range = 3;     // the colors between two, over a range of values

    /// f_83572370
    void Update();
    /// Shows the buffer's picture in other colors (debug_object_draw_b, pass_shadow_copy)
    void DrawColor(agl::DrawHolder& holder, agl::RenderBuffer& buffer, const agl::Viewport& viewport,
                   const agl::TextureData& picture) const;

    u8 reserved000[0x38] = {};
    s32 viewCount = 0;                       // +0x038
    u8 pad03c[4] = {};
    View* pViews = nullptr;                  // +0x040
    ViewWorkEndD8Flag flags = ViewWorkEndD8Flag::None;  // +0x048
    u8 reserved049[3] = {};
    u32 colorFlags = 0;                      // +0x04c: bit 0: the copied picture stays for the frame
    u8 reserved050[4] = {};
    s32 kind = 0;                            // +0x054
    s32 state = 0;                           // +0x058
    u8 reserved05c[0x98 - 0x5c] = {};
    u32 brightness = 0;                      // +0x098: how it is measured
    u32 whitePoint = 0;                      // +0x09c
    s32 comparison = 0;                      // +0x0a0
    s32 mode = Mode_Off;                     // +0x0a4: Mode_*, of DrawColor
    s32 colorOff = 0;                        // +0x0a8: DrawColor draws only when it is 0
    u8 reserved0ac[0xc0 - 0xac] = {};
    agl::UniformBlock constants;             // +0x0c0
    u8 reserved148[4] = {};
    u32 unk14c = 0;                          // +0x14c
    u32 unk150 = 0;                          // +0x150
    u8 reserved154[0x34] = {};
    s32 width = 0;                           // +0x188: the grid's
    u8 reserved18c[0x1c] = {};
    s32 height = 0;                          // +0x1a8
    u8 reserved1ac[0x1c8 - 0x1ac] = {};
    f32 colorA[4] = {};                      // +0x1c8
    u8 reserved1d8[0x1f0 - 0x1d8] = {};
    f32 colorB[4] = {};                      // +0x1f0
    u8 reserved200[0x218 - 0x200] = {};
    f32 opacity = 0.0f;                      // +0x218
    u8 reserved21c[0x238 - 0x21c] = {};
    f32 rangeBegin = 0.0f;                   // +0x238
    u8 reserved23c[0x258 - 0x23c] = {};
    f32 rangeEnd = 0.0f;                     // +0x258
    u8 reserved25c[0x278 - 0x25c] = {};
    u32 channels = 0;                        // +0x278

private:
    void SetColorConstants(agl::DrawHolder& holder, const agl::ShaderProgram& program) const;
    void ReadValues(View& view);
};
static_assert(NN_OFFSETOF(ViewWorkEndD8, pViews) == 0x40);
static_assert(NN_OFFSETOF(ViewWorkEndD8, kind) == 0x54);
static_assert(NN_OFFSETOF(ViewWorkEndD8, constants) == 0xc0);
static_assert(NN_OFFSETOF(ViewWorkEndD8, unk14c) == 0x14c);
static_assert(NN_OFFSETOF(ViewWorkEndD8, width) == 0x188);
static_assert(NN_OFFSETOF(ViewWorkEndD8, height) == 0x1a8);
static_assert(NN_OFFSETOF(ViewWorkEndD8, brightness) == 0x98);
static_assert(NN_OFFSETOF(ViewWorkEndD8, colorOff) == 0xa8);
static_assert(NN_OFFSETOF(ViewWorkEndD8, colorA) == 0x1c8);
static_assert(NN_OFFSETOF(ViewWorkEndD8, opacity) == 0x218);
static_assert(NN_OFFSETOF(ViewWorkEndD8, rangeEnd) == 0x258);
static_assert(NN_OFFSETOF(ViewWorkEndD8, channels) == 0x278);

/// What the GPU writes of a debug line's values (a block of GpuDebugBlock)
struct GpuDebugLine {
    u32 begin = 0;             // the low half the depth, the high half the place
    u32 end = 0xffffffff;      // the same
    u32 value = 0;
    u32 reserved0c = 0;
};
struct GpuDebugBlock {
    static constexpr s32 LineCount = 16;

    u32 sampleCount = 0;       // +0x000
    u32 nearestDepth = 0xffffffff; // +0x004
    u32 farthestDepth = 0;     // +0x008
    u32 total = 0;             // +0x00c
    GpuDebugLine lines[LineCount];   // +0x010
    u32 reserved110[3] = {};   // +0x110
    u32 unk11c = 0xffffffff;   // +0x11c
    u8 reserved120[0x60] = {};
};
static_assert(sizeof(GpuDebugBlock) == 0x180);

/// A debug line as its listener is told of it
struct GpuDebugEvent {
    u64 unk00[2] = {};              // +0x00: the request's
    u32 unk10 = 0;
    u32 pad14 = 0;
    u64 line = 0;                   // +0x18: the line's of the request
    f32 begin[2] = {};              // +0x20: place (of 16), depth
    f32 end[2] = {};                // +0x28
    f32 nearestDepth = 0.0f;        // +0x30
    f32 farthestDepth = 0.0f;       // +0x34
    f32 value = 0.0f;               // +0x38: the line's mean, of 16
    f32 meanDepth = 0.0f;           // +0x3c
    s32 sampleCount = 0;            // +0x40
    u32 pad44 = 0;
    const struct GpuDebugTarget* pTarget = nullptr;   // +0x48
    u32 viewInfo[3] = {};           // +0x50: the target's
    u32 pad5c = 0;
};
static_assert(sizeof(GpuDebugEvent) == 0x60);

struct GpuDebugRequest {
    u64 unk00[2] = {};
    u32 unk10 = 0;
    u32 pad14 = 0;
    u64 lines[16] = {};             // +0x18
};
static_assert(sizeof(GpuDebugRequest) == 0x98);

struct RenderPipelineDeferred;

/// One of a view's copies of the debug blocks
struct GpuDebugTarget {
    sead::Frustum frustum;          // +0x000: the view's camera's (ViewWorkEnd::WriteView; its engine word not copied)
    u32 viewInfo[3] = {};           // +0x270: the view's slot, its target's width and height
    s32 blockCount = 0;             // +0x27c: the block's elements
    u32 requestCount = 0;           // +0x280
    u8 pad284[4] = {};
    const GpuDebugRequest* pRequests = nullptr;   // +0x288
    agl::UniformBlock depthBlock;   // +0x290: the debug distance's depth in the frustum's range (one float)
    agl::ShaderStorageBlock blocks;   // +0x318
};
static_assert(NN_OFFSETOF(GpuDebugTarget, viewInfo) == 0x270);
static_assert(NN_OFFSETOF(GpuDebugTarget, depthBlock) == 0x290);
static_assert(NN_OFFSETOF(GpuDebugTarget, blocks) == 0x318);
static_assert(sizeof(GpuDebugTarget) == 0x3a8);

/// GpuDebugView::flags
enum class GpuDebugViewFlag : u8 {
    None = 0,
    Pick = 1u << 0,                 // the model under a point is looked for in the view
};
NN_UTIL_ENUM_FLAGS(GpuDebugViewFlag)

struct GpuDebugView {
    GpuDebugViewFlag flags = GpuDebugViewFlag::None;  // +0x00
    u8 targetIndex = 0;             // +0x01
    u8 pad02[6] = {};
    s32 targetCount = 0;            // +0x08
    u8 pad0c[4] = {};
    GpuDebugTarget* pTargets = nullptr;   // +0x10
    agl::ShaderStorageBlock block;  // +0x18: the view's own, reset each frame
    u8 reservedA8[0x50] = {};
};
static_assert(sizeof(GpuDebugView) == 0xf8);

/// ViewWorkEnd::flags
enum class ViewWorkEndFlag : u32 {
    None = 0,
    On = 1u << 0,
    Unk1 = 1u << 1,                       // as DefaultDebugBlock: Mask_Unk17
    Unk2 = 1u << 2,                 // Mask_Unk18
    ClearsColor = 1u << 3,   // the targets are cleared to its color
    NoOpaPolygonOffset = 1u << 4,   // the views' offset and scale are 0
    NoXluPolygonOffset = 1u << 5,
    NoRevPolygonOffset = 1u << 6,
    Visualize = 1u << 8,   // the models are drawn with a debug value as their colour (and there is no frame override)
    DefaultDebugBlock = 1u << 9,   // the views' shaders take the default block, not the debug view's
    Unk11 = 1u << 11,   // into the views' Flag_Unk2
    VisualizeWithPick = 1u << 12,   // (the name is a guess)
    SetupBit1 = 1u << 13,   // into every view's setupFlags bit 1, as GpuDebugViewFlag::Pick into one's
    SetupBit2 = 1u << 16,   // ... bit 2
    SetupBit3 = 1u << 17,   // ... bit 3
    Unk19 = 1u << 19,   // into the views' ViewFlag_Unk2
    KeepTextures = 1u << 20,
    PickIntoOwnTarget = 1u << 21,
};
NN_UTIL_ENUM_FLAGS(ViewWorkEndFlag)

/// The pipeline's object +0x32f0
struct ViewWorkEnd {
    static constexpr u32 Mask_On = 1u << 16;
    static constexpr u32 Mask_Unk17 = 1u << 17;
    static constexpr u32 Mask_Unk18 = 1u << 18;
    static constexpr s32 ViewBits = 16;
    static constexpr u8 Mode_OneView = 0;
    static constexpr u8 Mode_FromView = 1;
    static constexpr u8 Mode_UpToView = 2;
    static constexpr u8 Mode_AllViews = 3;

    u8 reserved00[0x10] = {};
    ViewWorkEndFlag flags = ViewWorkEndFlag::None;   // +0x10
    u32 mask = 0;    // +0x14: Mask_*, and below them a bit per view
    u8 view = 0;     // +0x18
    u8 mode = 0;     // +0x19: Mode_*: the views taken
    u8 reserved1a[7] = {};
    u8 debugMode = 0;                                // +0x21: 2, 3: into the views' 1, 2
    u8 reserved22[6] = {};
    u8 colorBytes[4] = {};                           // +0x28: alpha first
    u8 reserved2c[0x54] = {};
    f32 debugDistance = 0.0f;                        // +0x80: the distance whose depth the targets' depth blocks hold
    s32 lineCount = 0;                               // +0x84: the debug lines read
    u32 debugViewCount = 0;                          // +0x88: a view slot at or past it takes view 0
    u8 pad8c[4] = {};
    GpuDebugView* pDebugViews = nullptr;             // +0x90
    sead::AnyDelegate1<GpuDebugEvent&> lineCallback;   // +0x98
    u8 reservedB8[0x20] = {};
    ViewWorkEndD8* pUnkD8 = nullptr;                 // +0xd8: null: none

    /// The mask by the flags and the mode
    void UpdateMask();
    /// The view's part of the update (from view_bias_table_update)
    GUEST_REPLACE(render_view_debug_settings) void BeginView(RmViewRecord& view);
    /// The view's current debug target from its setup: its camera's frustum, the view's slot and target size, no
    /// blocks yet, and (with requests) the debug distance's depth in the frustum's range
    GUEST_REPLACE(debug_view_write) void WriteView(const RmViewRecord& view, const RenderPipelineDeferred& deferred);
    /// The debug draws after the opaque models (pass_visualize_opa_debug)
    void DrawOpaque(agl::DrawHolder& holder, RmViewRecord& view) const;
    /// The debug draws after the translucent models (pass_visualize_debug)
    void DrawTranslucent(agl::DrawHolder& holder, RmViewRecord& view) const;
    /// Whether the model under a point is looked for in the view
    bool IsPicked(const RmViewRecord& view) const;
    /// A queue's models, for which one is under the point (pass_pick_debug)
    void DrawPicked(agl::DrawHolder& holder, RmViewRecord& view, RenderQueue& queue, u32 itemMask, bool isXlu) const;

private:
    void DrawVisualized(agl::DrawHolder& holder, RmViewRecord& view, const char* pName, RenderQueue& queue, u32 itemMask, s32 pass) const;
    void ReadLines(GpuDebugTarget& target);
    void ResetLines(GpuDebugTarget& target);
};

/// PipelineObject3b78::flags
enum class PipelineObject3b78Flag : u8 {
    None = 0,
    On = 3,   // both bits
};
NN_UTIL_ENUM_FLAGS(PipelineObject3b78Flag)

/// The pipeline's object +0x3b78
struct PipelineObject3b78 {
    u8 reserved000[0x10c] = {};
    PipelineObject3b78Flag flags = PipelineObject3b78Flag::None;   // +0x10c
};
static_assert(NN_OFFSETOF(PipelineObject3b78, flags) == 0x10c);

/// The frame's first step's engine calls (not ported)
bool BeginObject3108Frame(void* pObject);   // true: the object's flag +0x2a70 bit 7 is on after it
u32 GetFrameCounter();

/// What the pipeline's depths are made from and read as
enum class PipelineDepthFlag : u8 {
    None = 0,
    BloomDepth = 1u << 1,          // the bloom takes another depth than the linear one
    ReducedFromLinear = 1u << 4,   // DrawLinearDepthSteps makes the half size from the linear depth
    ClearLinearDepth = 1u << 7,    // the full linear depth is cleared before it is drawn
};
NN_UTIL_ENUM_FLAGS(PipelineDepthFlag)

/// RenderPipeline::recordFlags: what the pipeline records ahead of the layers
enum class PipelineRecordFlag : u8 {
    None = 0,
    ProfiledStep2 = 1u << 0,   // the 3D layer's step 2 is recorded with the profiled steps
    Jobs = 1u << 1,            // the render jobs' lists are recorded
};
NN_UTIL_ENUM_FLAGS(PipelineRecordFlag)

/// RenderPipeline::passEnable
enum class PassEnableFlag : u8 {
    None = 0,
    Register = 1u << 0,
    Jobs = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(PassEnableFlag)

/// RenderPipeline::jobFlags3b15
enum class PipelineFlag3b15 : u8 {
    None = 0,
    ItemsChanged = 1u << 1,
    LastVfxGroup = 1u << 3,   // into the views' vfxFlags
    CopyClocks = 1u << 5,
    Jobs = 1u << 6,   // the passes' jobs are registered
};
NN_UTIL_ENUM_FLAGS(PipelineFlag3b15)

/// RenderPipeline::flags2ee1
enum class PipelineOutputFlag : u8 {
    None = 0,
    FilterForced = 1u << 0,   // savedFrameFilter holds the settings
    QuarterLast = 1u << 1,   // the quarter target's pass is drawn after the reduced one's
    ToneTarget = 1u << 2,   // the tone target gate on
    ToneMapped = 1u << 3,   // pass 0x20's gate on
};
NN_UTIL_ENUM_FLAGS(PipelineOutputFlag)

/// RenderPipeline::flags2ee2
enum class PipelineHalfColorFlag : u8 {
    None = 0,
    HalfColor = 1u << 0,   // passed on to the half color, inverted (the early one)
    LateHalfColor = 1u << 1,   // (the late one)
    XluHalfColor = 1u << 2,   // (the one before the blended models' depth)
};
NN_UTIL_ENUM_FLAGS(PipelineHalfColorFlag)

/// RenderPipeline::flags2ef8
enum class PipelineFlag2ef8 : u8 {
    None = 0,
    NoGBuffer = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(PipelineFlag2ef8)

/// RenderPipeline::flags2ef9
enum class PipelineFlag2ef9 : u8 {
    None = 0,
    ToneTarget = 1u << 0,   // the tone target gate on
    ZPrePassColorWrite = 1u << 1,   // pass 5 writes colour
    GBufferXlu = 1u << 2,   // pass 9 is drawn though nothing asks for it
};
NN_UTIL_ENUM_FLAGS(PipelineFlag2ef9)

/// RenderPipeline::flags3200
enum class PipelineCullFlag : u32 {
    None = 0,
    TakesGroups = 1u << 0,   // the model groups can still be listed: cleared as the queue build begins
    SortGroups = 1u << 3,
    SortVisibleHeads = 1u << 4,
    GatherPending = 1u << 12,   // cleared once the queue sets are gathered
};
NN_UTIL_ENUM_FLAGS(PipelineCullFlag)

/// RenderPipeline::flags3204
enum class PipelineCullOption : u32 {
    None = 0,
    CycleStep = 1u << 0,   // the QueueBuildFlag of the name, when the frame asks for it
    SkipCascadeCalls = 1u << 1,   // the QueueBuildFlag of the name
    LodCount = 1u << 2,   // the QueueBuildFlag of the name
};
NN_UTIL_ENUM_FLAGS(PipelineCullOption)

/// RenderPipeline::flags3b16
enum class PipelineFlag3b16 : u8 {
    None = 0,
    ViewTests = 1u << 0,   // the shapes are tested against the views, the cameras have an occluder and a depth grid
    Occluder = 1u << 1,   // the depth grid is read back, for the occluder of the cull
    Unk2 = 1u << 2,   // into the views' Flag_Unk4
    ConfigQueueBit = 1u << 3,   // the view phase 4 copies queue 0's flag bit 1
    EnvObjectBlocks = 1u << 4,   // the environment objects' storage blocks are used
    VfxCompute = 1u << 5,   // the effects' compute runs in the 3D layer's step 4
    Queue5 = 1u << 6,   // into the views' Flag54dc_Queue5
    KeyBit45 = 1u << 7,   // the sort keys take bit 45 (by the options)
};
NN_UTIL_ENUM_FLAGS(PipelineFlag3b16)

/// RenderPipeline::flags3b18
enum class PipelineFlag3b18 : u8 {
    None = 0,
    KeepClocks = 1u << 5,   // PipelineFlag3b14::StopClocks does not count
    TwoCopies = 1u << 6,   // the blocks' copies alternate
    Unk7 = 1u << 7,   // on with TwoCopies: no QueueBuildFlag::CycleStep (meaning unknown)
};
NN_UTIL_ENUM_FLAGS(PipelineFlag3b18)

/// RenderPipeline::flags3b1c
enum class PipelineFlag3b1c : u32 {
    None = 0,
    FrameJobsDone = 1u << 1,
    Began = 1u << 2,
    ViewsBegan = 1u << 3,
    ViewsStarted = 1u << 4,
    BiasesSet = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(PipelineFlag3b1c)

/// RenderPipeline::flags3b20
enum class PipelineFlag3b20 : u8 {
    None = 0,
    UpdatesEnvObjects = 1u << 0,
    ClusterList = 1u << 3,   // the light clusters are made by a list of their own
    EarlyCompute = 1u << 4,
};
NN_UTIL_ENUM_FLAGS(PipelineFlag3b20)

/// RenderPipeline::flags3b24
enum class PipelineFlag3b24 : u32 {
    None = 0,
    CullWithMainCamera = 1u << 11,
    NoViewTests = 1u << 12,
    NoOccluder = 1u << 13,
    OpaItemBit9 = 1u << 17,   // pass 0x15's item mask bit 9
    NoDepthGrid = 1u << 22,   // the depth grid is not read; every camera counts as a cut
};
NN_UTIL_ENUM_FLAGS(PipelineFlag3b24)

/// RenderPipeline::queueBuildFlags
enum class QueueBuildFlag : u16 {
    None = 0,
    // ShapeCullFlag::kNearFlag: with the config pipeline's pOcclusionQuery, by the option of the name
    OcclusionQuery = 1u << 0,
    ViewTests = 1u << 3,   // ShapeCullFlag::kViewTests
    Occluder = 1u << 4,   // ModelCullFlags::kOccluder
    LodCount = 1u << 5,   // ModelCullFlags::kLodCount
    SkipCascadeCalls = 1u << 6,   // ShapeCullFlag::kSkipCascadeCalls
    CycleStep = 1u << 7,   // ShapeCullFlag::kCycleStepBit
    GeometryCulling = 1u << 8,   // ModelCullFlags::kRecordFlags8Bit: the config pipeline's pGeometryCulling is on
};
NN_UTIL_ENUM_FLAGS(QueueBuildFlag)

/// RenderPipeline::flags3b14
enum class PipelineFlag3b14 : u8 {
    None = 0,
    StopClocks = 1u << 0,
    NextCameraCut = 1u << 1,   // copied into CameraCut
    CameraCut = 1u << 2,   // told to the views' cameras (RmViewRecord::WriteCameras)
    ViewJobs = 1u << 3,   // off: the views' Flag_NoJobs
    VfxB = 1u << 4,                                           // into the views' vfxFlags
    PostEffects = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(PipelineFlag3b14)

/// The pipeline L
class RenderPipeline {
public:
    static constexpr u32 ForcedFilterPreset = 2;
    static constexpr s32 ForcedFilterQuality = 6;
    static constexpr u8 LateCompute_InStep4 = 2;              // of lateCompute
    static constexpr s32 FrameJob_Effects = 0;
    static constexpr s32 FrameJob_DepthReadBack = 1;
    static constexpr s32 FrameJob_Clocks = 2;
    static constexpr s32 FrameJob_Listener = 3;               // and on
    static constexpr s32 FrameJob_Count = 0x23;
    static constexpr s32 ProbeTextureSlot = 22;
    static constexpr s32 ViewStart_Views = 0;                 // the steps after the views' own
    static constexpr s32 ViewStart_Changes = 1;
    static constexpr s32 ViewStart_Count = 2;
    static constexpr s32 QueueBuildBit_ZPrePassOcclusionQuery = 1;  // (ShapeCullFlag::kQueryAllocBit)
    static constexpr s32 QueueBuildBit_SamplesPassedQuery = 2;  // (ShapeCullFlag::kQueryRotateBit)
    static constexpr s32 ViewPhaseLast = 0x2a;
    static constexpr s32 ViewPhaseListenerFirst = 11;

    static constexpr s32 MaxWorkItems = 6;

    /// Adds a queue to the frame's list, while there is room
    void ListQueue(RenderQueue& queue) {
        const s32 index = nn::os::AtomicRef<s32>(listCount).fetch_add(1);
        if (index < listCapacity) ppList[index] = &queue;
    }

    u8 reserved0000[0x38] = {};
    PipelineObject38* pObject38 = nullptr;        // +0x038
    u8 reserved0040[0xc8 - 0x40] = {};
    u32 shapeSlotCount = 0;                       // +0x0c8: its own shapes' slots (as a model unit)
    u8 reserved00cc[4] = {};
    PipelineShapeSlot* pShapeSlots = nullptr;     // +0x0d0: a slot past the count: the first
    u8 reserved00d8[0x130 - 0xd8] = {};
    s32 viewCount = 0;                            // +0x130
    u8 reserved0134[4] = {};
    RmViewRecord* pViews = nullptr;               // +0x138
    PassEnableFlag passEnable[RenderPassCount] = {};  // +0x140
    u8 reserved0163[0x168 - 0x163] = {};
    const RenderOptions* pOptions = nullptr;      // +0x168
    s32 workItemCount = 0;                        // +0x170
    s32 workItemCapacity = 0;                     // +0x174
    ViewWorkItem* const* ppWorkItems = nullptr;   // +0x178
    ViewWorkItem* workItems[MaxWorkItems] = {};   // +0x180: ppWorkItems' memory
    u32 workItemChanges[MaxWorkItems] = {};       // +0x1b0: the items' changeCount the views were told of
    u8 object01c8[0x1f0 - 0x1c8] = {};            // +0x1c8: a work item (not typed here)
    const void* pProbeTexture = nullptr;          // +0x1f0: the views' texture ProbeTextureSlot
    u8 reserved01f8[0x3b8 - 0x1f8] = {};
    const void* pSnapshotTexture = nullptr;       // +0x3b8: the views' texture 22 while pSnapshot draws
    u8 reserved03c0[0xae0 - 0x3c0] = {};
    SunShadowModule shadowModule;                 // +0xae0
    RenderViewHelper viewHelper;                  // +0x19e8
    ViewItemRenderer itemRenderer;                // +0x1a98
    const DeferredOptions* pDeferredOptions = nullptr;   // +0x1b60
    u8 reserved1b68[8] = {};
    RenderPassConfig* pPassConfig = nullptr;      // +0x1b70 (of the object at +0x1b58)
    u8 turns[0x1b80 - 0x1b78] = {};               // +0x1b78: the view turns' object
    s32 viewTurnCount = 0;                        // +0x1b80
    u8 reserved1b84[4] = {};
    ViewTurn* pViewTurns = nullptr;               // +0x1b88
    u8 viewTurnFrame = 0;                         // +0x1b90: counted up each frame
    u8 viewTurnPeriod = 0;                        // +0x1b91: 0, 1: every view every frame
    u8 reserved1b92[0x1d58 - 0x1b92] = {};
    u8 ndsrLayer[0x2050 - 0x1d58] = {};           // +0x1d58: a SmaaLayer (its draw: ndsr_layer_draw)
    const ToneMappingGate* pToneGate = nullptr;   // +0x2050
    agl::FilterAA frameFilter;                    // +0x2058: the filter of the output (agl's anti-aliasing filter)
    u8 reserved2e20[0x2ea8 - 0x2e20] = {};
    FrameFilterSettings savedFrameFilter;         // +0x2ea8: the filter's settings before the config forced its own
    OutlineDepth* pOutlineDepth = nullptr;        // +0x2ed0: not null: passes 0x21, 0x22
    ShadingSet* pShading = nullptr;               // +0x2ed8
    PipelineDepthFlag depthFlags = PipelineDepthFlag::None;   // +0x2ee0
    PipelineOutputFlag flags2ee1 = PipelineOutputFlag::None;  // +0x2ee1
    PipelineHalfColorFlag flags2ee2 = PipelineHalfColorFlag::None;  // +0x2ee2
    u8 reserved2ee3 = 0;
    ViewTarget unusedTargets = ViewTarget::None;  // +0x2ee4: the targets given back at the end of step 4
    s32 preDeferredCount = 0;                     // +0x2ee8: >= 1: passes 0xa..0xc, 0xe
    u8 reserved2eec[4] = {};
    ModelUnit* const* ppPreDeferredUnits = nullptr;   // +0x2ef0: preDeferredCount
    PipelineFlag2ef8 flags2ef8 = PipelineFlag2ef8::None;  // +0x2ef8
    PipelineFlag2ef9 flags2ef9 = PipelineFlag2ef9::None;  // +0x2ef9
    u8 reserved2efa[0x2f00 - 0x2efa] = {};
    u8 probeCapture[8] = {};                      // +0x2f00: the object of the probes' drawing
    const ProbeOptions* pProbeOptions = nullptr;  // +0x2f08
    u8 reserved2f10[0x30f0 - 0x2f10] = {};
    agl::env::CubeManager* pProbes = nullptr;     // +0x30f0
    Reflection* pReflection = nullptr;            // +0x30f8
    LightPrePass* pLightPrePass = nullptr;        // +0x3100: the view phase 3's object, the light pre-pass (null: none)
    void* pLightMap = nullptr;                    // +0x3108: the view phase 8's
    u8 reserved3110[0x3200 - 0x3110] = {};
    PipelineCullFlag flags3200 = PipelineCullFlag::None;  // +0x3200
    PipelineCullOption flags3204 = PipelineCullOption::None;  // +0x3204
    u32 cullViewCount = 0;                        // +0x3208 (zeroed each frame): the queue sets given out
    u8 reserved320c[0x3240 - 0x320c] = {};
    s32 singleGroupCount = 0;                     // +0x3240: the groups of one head, culled where they are updated
    s32 singleGroupCapacity = 0;                  // +0x3244 (a group that finds a list full is left out, but counted)
    ModelGroup** ppSingleGroups = nullptr;        // +0x3248
    s32 groupCount = 0;                           // +0x3250: the groups whose visible heads are listed first
    s32 groupCapacity = 0;                        // +0x3254
    ModelGroup** ppGroups = nullptr;              // +0x3258: the most heads first when they are sorted
    s32 sharedGroupCount = 0;                     // +0x3260: the groups of CullGroups
    s32 sharedGroupCapacity = 0;                  // +0x3264
    ModelGroup** ppSharedGroups = nullptr;        // +0x3268
    const RenderPipeline* pConfigPipeline = nullptr;   // +0x3270: whose pass config the queue sets take
    u32 queueSetCount = 0;                        // +0x3278: a set index at or past it uses set 0
    u8 reserved327c[4] = {};
    ModelView* pQueueSets = nullptr;         // +0x3280
    s32 visibleHeadCount = 0;                     // +0x3288: the listed groups' visible heads
    s32 visibleHeadCapacity = 0;                  // +0x328c
    ModelGroupNode** ppVisibleHeads = nullptr;    // +0x3290
    u8 reserved3298[8] = {};
    QueueBuildFlag queueBuildFlags = QueueBuildFlag::None;  // +0x32a0: the frame's
    u8 gatherCount = 0;                           // +0x32a2: the queue sets the build gathers
    u8 reserved32a3[3] = {};
    u8 sortModes[RenderQueueCount] = {};          // +0x32a6: RenderQueue::sortMode by queue
    u8 reserved32ac[4] = {};
    s32 listCount = 0;                            // +0x32b0 (zeroed each frame): the queues listed
    s32 listCapacity = 0;                         // +0x32b4
    RenderQueue** ppList = nullptr;               // +0x32b8: the non-empty queues, by record count, largest first
    s32 singleGroupClaims = 0;                    // +0x32c0: the groups (heads) the threads took, and those done
    s32 singleGroupsDone = 0;                     // +0x32c4
    s32 groupClaims = 0;                          // +0x32c8
    s32 groupsDone = 0;                           // +0x32cc
    s32 sharedGroupClaims = 0;                    // +0x32d0
    s32 sharedGroupsDone = 0;                     // +0x32d4
    s32 visibleHeadClaims = 0;                    // +0x32d8
    s32 visibleHeadsDone = 0;                     // +0x32dc
    s32 gatherClaims = 0;                         // +0x32e0 (zeroed each frame)
    s32 gathersDone = 0;                          // +0x32e4 (zeroed each frame)
    s32 finishClaims = 0;                         // +0x32e8 (zeroed each frame)
    s32 finishesDone = 0;                         // +0x32ec (zeroed each frame)
    ViewWorkEnd* pObject32f0 = nullptr;                  // +0x32f0: the view work's last step (null: none)
    void* pObject32f8 = nullptr;                  // +0x32f8 (null: none)
    PipelineObject3300* pObject3300 = nullptr;    // +0x3300
    const PipelineObject3308* pObject3308 = nullptr;   // +0x3308
    EnvObjectSet envObjects;                      // +0x3310
    u8 reserved35f8[0x38e0 - 0x35f8] = {};
    u8 object38e0[0x3ae8 - 0x38e0] = {};          // +0x38e0: each view has a pointer to it (not typed here)
    EnvFileObject* pFirstEnvFile = nullptr;       // +0x3ae8: (the object's +0x208) its set takes the files' objects
    u32 envBlockCount = 0;                        // +0x3af0: ViewSetup's
    u8 reserved3af4[0x3b00 - 0x3af4] = {};
    s32 envFileCount = 0;                         // +0x3b00: (the object +0x38e0's) the environment files made
    u8 reserved3b04[4] = {};
    const char* pEnvFileName = nullptr;           // +0x3b08
    u32 settingsChanged = 0;                      // +0x3b10: != 0: the view settings changed (zeroed each frame)
    PipelineFlag3b14 flags3b14 = PipelineFlag3b14::None;  // +0x3b14
    PipelineFlag3b15 jobFlags3b15 = PipelineFlag3b15::None;  // +0x3b15
    PipelineFlag3b16 flags3b16 = PipelineFlag3b16::None;  // +0x3b16
    u8 reserved3b17 = 0;
    PipelineFlag3b18 flags3b18 = PipelineFlag3b18::None;  // +0x3b18
    PipelineRecordFlag recordFlags = PipelineRecordFlag::None;   // +0x3b19
    u8 reserved3b1a[2] = {};
    PipelineFlag3b1c flags3b1c = PipelineFlag3b1c::None;  // +0x3b1c
    PipelineFlag3b20 flags3b20 = PipelineFlag3b20::None;  // +0x3b20
    u8 reserved3b21[3] = {};
    PipelineFlag3b24 flags3b24 = PipelineFlag3b24::None;  // +0x3b24
    u8 reserved3b28[4] = {};
    u32 viewMask = 0;                             // +0x3b2c (zeroed each frame): a bit per view that draws, by slot
    u8 reserved3b30[0x3b38 - 0x3b30] = {};
    u8 lateCompute = 0;                           // +0x3b38: 0: the async compute is started before the layer's passes
    u8 layerMask = 0;                             // +0x3b39: the layers whose models are shown
    u8 blockCopy = 0;                             // +0x3b3a: the uniform blocks' copy the frame writes
    s8 primaryView = -1;                          // +0x3b3b (-1 each frame): the slot of the view of lowest priority value
    f32 timeScale = 1.0f;                         // +0x3b3c: of the frame's step
    f32 clockStep = 0.0f;                         // +0x3b40: the step the clocks took
    u32 cullMask = 0;                             // +0x3b44: the model views' cullMaskBits
    agl::ShaderStorageBlock* pEnvObjectBlock = nullptr;            // +0x3b48: null: none
    agl::ShaderStorageBlock* pEnvObjectDataBlock = nullptr;  // +0x3b50
    agl::ShaderStorageBlock* pClusterData = nullptr;               // +0x3b58: the light clusters' data
    RenderPipelineListener* pListener = nullptr;  // +0x3b60
    PipelineObject3b68* pSnapshot = nullptr;      // +0x3b68: the views' camera 4 (null: none)
    void* pOcclusionQuery = nullptr;              // +0x3b70: the view phase 6's object (null: none)
    const PipelineObject3b78* pGeometryCulling = nullptr;  // +0x3b78
    PipelineEffects* pEffects = nullptr;          // +0x3b80
    VfxQueueSet* pVfxQueues = nullptr;            // +0x3b88
    const FrameOverride* pFrameOverride = nullptr;   // +0x3b90
    u8 reserved3b98[0x3bd8 - 0x3b98] = {};
    SceneClock clocks[4] = {};                    // +0x3bd8: the scene's clocks
    u32 frame = 0;                                // +0x3bf8
    u32 sceneChangeCount = 0;                     // +0x3bfc: counted up when the view settings change
    u32 sceneChangeHash = 0;                      // +0x3c00: CRC-32 of the pipeline's address and sceneChangeCount
    u8 reserved3c04[4] = {};
    agl::lyr::ListRecorder* pJobRecorder = nullptr;   // +0x3c08: where the render jobs' lists are recorded (none: no jobs)
    u32 entryLimit = 0;                           // +0x3c10: an entry index at or past it uses entry 0
    u8 reserved3c14[4] = {};
    RenderJobEntry* pEntries = nullptr;           // +0x3c18
    u32 entryCounter = 0;                         // +0x3c20 (zeroed each frame)
    u8 reserved3c24[4] = {};
    s32 jobCount = 0;                             // +0x3c28 (zeroed each frame): the jobs the schedulers run
    s32 pointerLimit = 0;                         // +0x3c2c
    RenderJobEntry** ppPointers = nullptr;        // +0x3c30: the entries, for the schedulers' sort by hint
    u32 recordsPerJob = 0;                        // +0x3c38
    s32 maxJobs = 0;                              // +0x3c3c
    u32 claimLimit = 0;                           // +0x3c40: a view slot at or past it claims from counter 0
    u8 reserved3c44[4] = {};
    ViewPhaseClaim* pClaims = nullptr;            // +0x3c48: by view slot
    u32 cameraFlagMask = 0;                       // +0x3c50: into every view's viewMask
    s32 frameJobClaims = 0;                       // +0x3c54: the frame's jobs taken, and those done
    s32 frameJobsDone = 0;                        // +0x3c58
    s32 viewClaims = 0;                           // +0x3c5c: the calc threads' views taken, and those done
    s32 viewsDone = 0;                            // +0x3c60
    s32 viewStartClaims = 0;                      // +0x3c64: the two steps after them taken, and those done
    s32 viewStartsDone = 0;                       // +0x3c68
    s32 viewUpdateClaims = 0;                     // +0x3c6c: UpdateViews' jobs taken
    u8 reserved3c70[0x3c84 - 0x3c70] = {};
    s32 runCounter = 0;                           // +0x3c84 (zeroed each frame): the schedulers' claims

    /// The frame's first step (gsys_RenderPipelineViewWork.cpp): the block copies, the frame counter, the probes' queues,
    /// the view mask cleared
    void BeginFrame();
    /// Its steps (gsys_RenderPipelineBegin.cpp): the queue build's start (with QueueBuildFlag), then the views' turns
    /// and the tone settings (the pass config's forced ones, or the override's)
    void BeginQueueBuild(QueueBuildFlag flags);
    void BeginPostFrame(const FrameOverride* pOverride);
    void GetFrameFilterSettings(FrameFilterSettings& settings) const;
    void SetFrameFilterSettings(const FrameFilterSettings& settings);
    /// Two more: the environment files that changed, the probes' part after their object +0x3108
    void PollEnvFiles();
    void UpdateProbePart();
    /// Steps of the pipeline's creation (gsys_RenderPipelineCreate.cpp): the environment objects' storage blocks; the
    /// views, with the light clusters they share when the options ask for clusters; the views' claims
    void CreateEnvObjectBlocks(sead::Heap* pHeap);
    void CreateViews(const ViewHeaps& heaps);
    void CreateClusterData(sead::Heap* pHeap);
    void CreateViewClaims(s32 count, sead::Heap* pHeap);
    /// The pipeline's build (gsys_RenderPipelineBuild.cpp): its objects, work items, storage blocks, views, its own
    /// unit and group, the scene's material unit, the vfx queues and the job list
    GUEST_REPLACE(job_list_build_b) void Build(const PipelineBuildArgs& args, SetupAllocContext& context);

    /// The pipeline's queue setup (the build's first phase; gsys_RenderPipelineSetup.cpp): the views' unused vfx
    /// queues, the environment objects' storage blocks and frame start
    void SetupQueues();
    /// The calc's steps (gsys_CalcJobs.cpp). Each thread takes views (then the two steps after them) until none is left;
    /// true for the thread that did the last one.
    bool BeginClaimedViews();
    bool RunViewStarts();
    /// Counts a change when the views' settings or a work item's changed.
    void CheckSceneChanges();
    /// The view's start (gsys_RenderPipelineView.cpp): its blocks, cameras, occlusion depth, model view and queues
    void BeginView(s32 index);
    void SetViewEnvObjectBlocks(RmViewRecord& view);
    void BeginViewDepth(RmViewRecord& view);
    void SetEnvObjectView(const RmViewRecord& view);
    void SetViewQueues(RmViewRecord& view);
    /// The view's model view, the next one of the list. Its index (from the list's end on: the list's first is used).
    u32 SetupCullView(const RmViewRecord& view);
    /// The frame's jobs (gsys_RenderPipelineFrameJobs.cpp): each thread takes one after the other; arg.unk08 is set by
    /// the thread that did the last one
    void RunFrameJobs(f32 frameStep, RenderViewUpdateArg& arg);
    void RegisterEffects();
    void BeginDepthReadBack();
    void AdvanceClocks(f32 frameStep);
    void RequestObject3300();
    /// The engine's virtual +0x1c8 (not ported)
    void SetOption1c8(u32 index, bool isOn);
    /// The views' flags and depth biases
    void UpdateViewBiases();
    void UpdateViewBias(RmViewRecord& view);
    /// The work items and the listener told of a change of the items
    void NotifyItemsChanged();
    /// The model groups (gsys_RenderPipelineGroups.cpp). Each thread takes groups until none is left.
    void SortGroups();
    /// Updates the groups and lists their visible heads. True for the thread that did the last one: the list is done.
    bool ListVisibleHeads();
    void SortVisibleHeads();
    void CullVisibleHeads(s32 core);
    void CullSingleGroups(s32 core);
    /// The groups that are culled head by head; arg.unk08 is set when all are done
    void CullGroups(RenderViewUpdateArg& arg);
    /// A head's visible models: their callbacks, then their cull
    void CullVisible(ModelGroupNode& first, s32 core);
    static constexpr s32 ViewUpdateJobCount = 0x20;
    static constexpr u32 ViewUpdateStage = 1;
    /// The views' update (after each pass of the build): the listener's jobs 0..0x1f, shared by the threads that call
    /// this, then the environment objects' update
    void UpdateViews(RenderViewUpdateArg& arg);
    /// The gather of the queue set claimed as `claim`: its material groups, its flags, and each non-empty queue's
    /// sort mode and place in the list
    void GatherQueueSet(s32 claim);
    /// The list's sort by record count, largest first
    void SortQueueList();

    /// The frame's views (inline in the calc runner): the view mask, the primary view, the work items' start of each
    /// view, the primary view's flag
    void BeginViews();
    /// The view phases (one thread's share): for each view with Flag54dc_Phases, the indices claimed from its slot's
    /// counter until one is past ViewPhaseLast, each run (RunViewPhase) and followed by a yield
    void RunViewPhases(u64 viewportVtable);
    /// View phase `index` of the view: 0 its small block, 1 the items, 2 / 3 the shadow module's, 4 the view's flags,
    /// passes and config bit, 5 the slot's update, 6 / 8 the pipeline's objects (8: and the probe set's blocks), 7 /
    /// 9 the item renderer's and the helper's update, 11.. the listener's job index - 11
    void RunViewPhase(RmViewRecord& view, s32 index, u64 viewportVtable);
    /// The view work (one thread's share): for each view with Flag54dc_Phases, the indices claimed from its slot's work
    /// counter: the work items', then the view block's clocks, then the last step; a yield after each
    void RunViewWork();
    /// The view block's clock phases (time / period of the four clocks) and frame counter
    void WriteViewClocks(RmViewRecord& view);
    /// The view work's last step, with pObject32f0 (not ported)
    void FinishViewWork(RmViewRecord& view);
    /// The view phase 4's view flags update (it writes the view's flags54d8 and the config entries' flags6; not
    /// ported)
    void UpdateViewFlags(RmViewRecord& view);
    /// The view phase 5's update of a view slot (not ported)
    void UpdateViewSlot(u8 viewSlot);

    /// A view's passes (their keys, registration and jobs) in the engine's order, by the pipeline's options, the
    /// shadow module, the pass config and the view's flags; then the probe set's jobs and the listener's event.
    /// viewportVtable: agl::Viewport's (the keys' viewport)
    void CreateViewPasses(RmViewRecord& view, u64 viewportVtable);
    /// Pass `index`'s key for the view; registered (into the view's pass entry, with its queue's registered mask)
    /// when its queue has records for it and the pass is on, then its records cut into jobs when jobs are on
    void InitPass(RmViewRecord& view, s32 index, u64 viewportVtable);
    /// The pass key of shadow cascade `cascade` for the view (secondary: the item mask 0x20)
    void MakeCascadeKey(RenderPassKey& key, const RmViewRecord& view, u32 cascade, bool secondary,
                        u64 viewportVtable) const;
    /// Pass 0x20's tone target gate
    bool IsToneTargetOn(const RmViewRecord& view) const;

    /// A pass's queue cut into render jobs (with jobs on, the key's item mask inside the queue's required mask):
    /// recordCount / recordsPerJob jobs, at most maxJobs, each an equal share of the records, the last also the
    /// remainder; each gets an entry, its cost hint by the key's job hint mode, and a pointer.
    void CutQueueJobs(const void* pPass, RenderQueue* pQueue, const RenderPassKey* pKey);
    /// The schedulers' claim: the next job to run (render_job_record), or null when all are claimed.
    const RenderJobEntry* NextJob();
};
static_assert(NN_OFFSETOF(RenderPipeline, viewCount) == 0x130);
static_assert(NN_OFFSETOF(RenderPipeline, pViews) == 0x138);
static_assert(NN_OFFSETOF(RenderPipeline, passEnable) == 0x140);
static_assert(NN_OFFSETOF(RenderPipeline, workItemCount) == 0x170);
static_assert(NN_OFFSETOF(RenderPipeline, viewHelper) == 0x19e8);
static_assert(NN_OFFSETOF(RenderPipeline, itemRenderer) == 0x1a98);
static_assert(NN_OFFSETOF(RenderPipeline, pLightPrePass) == 0x3100);
static_assert(NN_OFFSETOF(RenderPipeline, pLightMap) == 0x3108);
static_assert(NN_OFFSETOF(RenderPipeline, envObjects) == 0x3310);
static_assert(NN_OFFSETOF(RenderPipeline, pEnvObjectBlock) == 0x3b48);
static_assert(NN_OFFSETOF(RenderPipeline, pVfxQueues) == 0x3b88);
static_assert(NN_OFFSETOF(RenderPipeline, flags3b14) == 0x3b14);
static_assert(NN_OFFSETOF(RenderPipeline, flags3b16) == 0x3b16);
static_assert(NN_OFFSETOF(RenderPipeline, viewTurnCount) == 0x1b80);
static_assert(NN_OFFSETOF(RenderPipeline, viewTurnPeriod) == 0x1b91);
static_assert(NN_OFFSETOF(RenderPipeline, savedFrameFilter) == 0x2ea8);
static_assert(NN_OFFSETOF(RenderPipeline, flags3204) == 0x3204);
static_assert(NN_OFFSETOF(RenderPipeline, queueBuildFlags) == 0x32a0);
static_assert(NN_OFFSETOF(RenderPipeline, ppSharedGroups) == 0x3268);
static_assert(NN_OFFSETOF(RenderPipeline, ppVisibleHeads) == 0x3290);
static_assert(NN_OFFSETOF(RenderPipeline, visibleHeadsDone) == 0x32dc);
static_assert(NN_OFFSETOF(RenderPipeline, workItemChanges) == 0x1b0);
static_assert(NN_OFFSETOF(RenderPipeline, settingsChanged) == 0x3b10);
static_assert(NN_OFFSETOF(RenderPipeline, viewClaims) == 0x3c5c);
static_assert(NN_OFFSETOF(RenderPipeline, sceneChangeHash) == 0x3c00);
static_assert(NN_OFFSETOF(RenderPipeline, layerMask) == 0x3b39);
static_assert(NN_OFFSETOF(RenderPipeline, lateCompute) == 0x3b38);
static_assert(NN_OFFSETOF(RenderPipeline, pSnapshotTexture) == 0x3b8);
static_assert(NN_OFFSETOF(RenderPipeline, unusedTargets) == 0x2ee4);
static_assert(NN_OFFSETOF(RenderPipeline, flags2ef8) == 0x2ef8);
static_assert(NN_OFFSETOF(RenderPipeline, probeCapture) == 0x2f00);
static_assert(NN_OFFSETOF(RenderPipeline, sceneChangeCount) == 0x3bfc);
static_assert(NN_OFFSETOF(RenderPipeline, pOcclusionQuery) == 0x3b70);
static_assert(NN_OFFSETOF(RenderPipeline, cullMask) == 0x3b44);
static_assert(NN_OFFSETOF(RenderPipeline, pGeometryCulling) == 0x3b78);
static_assert(NN_OFFSETOF(RenderPipeline, pObject32f0) == 0x32f0);
static_assert(NN_OFFSETOF(RenderPipeline, clocks) == 0x3bd8);
static_assert(NN_OFFSETOF(RenderPipeline, claimLimit) == 0x3c40);
static_assert(NN_OFFSETOF(RenderPipeline, pClaims) == 0x3c48);
static_assert(NN_OFFSETOF(RenderPipeline, pOptions) == 0x168);
static_assert(NN_OFFSETOF(RenderPipeline, shadowModule) == 0xae0);
static_assert(NN_OFFSETOF(RenderPipeline, pDeferredOptions) == 0x1b60);
static_assert(NN_OFFSETOF(RenderPipeline, pPassConfig) == 0x1b70);

/// The object the game hands the deferred passes as the pipeline's (its +0x1b58): the deferred options at its +0x8, the
/// pass configuration at its +0x18
struct RenderPipelineDeferred {
    u8 reserved00[8];
    const DeferredOptions* pDeferredOptions;   // +0x08
    u8 reserved10[8];
    RenderPassConfig* pPassConfig;             // +0x18
};
static_assert(NN_OFFSETOF(RenderPipelineDeferred, pPassConfig) - NN_OFFSETOF(RenderPipelineDeferred, pDeferredOptions) ==
              NN_OFFSETOF(RenderPipeline, pPassConfig) - NN_OFFSETOF(RenderPipeline, pDeferredOptions));
inline RenderPipelineDeferred* GetDeferredHolder(RenderPipeline& pipeline) {
    return nn::util::ContainerOf(&pipeline.pDeferredOptions, &RenderPipelineDeferred::pDeferredOptions);
}
inline RenderPipeline& GetPipelineOfDeferred(RenderPipelineDeferred& deferred) {
    return *nn::util::ContainerOf(&deferred.pDeferredOptions, &RenderPipeline::pDeferredOptions);
}
static_assert(NN_OFFSETOF(RenderPipeline, ndsrLayer) == 0x1d58);
static_assert(NN_OFFSETOF(RenderPipeline, pToneGate) == 0x2050);
static_assert(NN_OFFSETOF(RenderPipeline, frameFilter) == 0x2058);
static_assert(NN_OFFSETOF(RenderPipeline, pOutlineDepth) == 0x2ed0);
static_assert(NN_OFFSETOF(RenderPipeline, pShading) == 0x2ed8);
static_assert(NN_OFFSETOF(RenderPipeline, flags2ee1) == 0x2ee1);
static_assert(NN_OFFSETOF(RenderPipeline, preDeferredCount) == 0x2ee8);
static_assert(NN_OFFSETOF(RenderPipeline, flags2ef9) == 0x2ef9);
static_assert(NN_OFFSETOF(RenderPipeline, pProbeOptions) == 0x2f08);
static_assert(NN_OFFSETOF(RenderPipeline, pProbes) == 0x30f0);
static_assert(NN_OFFSETOF(RenderPipeline, pReflection) == 0x30f8);
static_assert(NN_OFFSETOF(RenderPipeline, flags3b24) == 0x3b24);
static_assert(NN_OFFSETOF(RenderPipeline, viewMask) == 0x3b2c);
static_assert(NN_OFFSETOF(RenderPipeline, flags3b18) == 0x3b18);
static_assert(NN_OFFSETOF(RenderPipeline, blockCopy) == 0x3b3a);
static_assert(NN_OFFSETOF(RenderPipeline, frame) == 0x3bf8);
static_assert(NN_OFFSETOF(RenderPipeline, primaryView) == 0x3b3b);
static_assert(NN_OFFSETOF(RenderPipeline, cullViewCount) == 0x3208);
static_assert(NN_OFFSETOF(RenderPipeline, pListener) == 0x3b60);
static_assert(NN_OFFSETOF(RenderPipeline, flags3b20) == 0x3b20);
static_assert(NN_OFFSETOF(RenderPipeline, envBlockCount) == 0x3af0);
static_assert(NN_OFFSETOF(RenderPipeline, pClusterData) == 0x3b58);
static_assert(NN_OFFSETOF(RenderPipeline, viewUpdateClaims) == 0x3c6c);
static_assert(NN_OFFSETOF(RenderPipeline, flags3200) == 0x3200);
static_assert(NN_OFFSETOF(RenderPipeline, pConfigPipeline) == 0x3270);
static_assert(NN_OFFSETOF(RenderPipeline, queueSetCount) == 0x3278);
static_assert(NN_OFFSETOF(RenderPipeline, gatherCount) == 0x32a2);
static_assert(NN_OFFSETOF(RenderPipeline, sortModes) == 0x32a6);
static_assert(NN_OFFSETOF(RenderPipeline, listCount) == 0x32b0);
static_assert(NN_OFFSETOF(RenderPipeline, ppList) == 0x32b8);
static_assert(NN_OFFSETOF(RenderPipeline, gatherClaims) == 0x32e0);
static_assert(NN_OFFSETOF(RenderPipeline, finishesDone) == 0x32ec);
static_assert(NN_OFFSETOF(RenderPipeline, pQueueSets) == 0x3280);
static_assert(NN_OFFSETOF(RenderPipeline, jobFlags3b15) == 0x3b15);
static_assert(NN_OFFSETOF(RenderPipeline, recordFlags) == 0x3b19);
static_assert(NN_OFFSETOF(RenderPipeline, pJobRecorder) == 0x3c08);
static_assert(NN_OFFSETOF(RenderPipeline, entryLimit) == 0x3c10);
static_assert(NN_OFFSETOF(RenderPipeline, pEntries) == 0x3c18);
static_assert(NN_OFFSETOF(RenderPipeline, entryCounter) == 0x3c20);
static_assert(NN_OFFSETOF(RenderPipeline, jobCount) == 0x3c28);
static_assert(NN_OFFSETOF(RenderPipeline, pointerLimit) == 0x3c2c);
static_assert(NN_OFFSETOF(RenderPipeline, ppPointers) == 0x3c30);
static_assert(NN_OFFSETOF(RenderPipeline, recordsPerJob) == 0x3c38);
static_assert(NN_OFFSETOF(RenderPipeline, maxJobs) == 0x3c3c);
static_assert(NN_OFFSETOF(RenderPipeline, runCounter) == 0x3c84);

/// RenderPipelineManager::singleSteps
enum class PipelineSingleStep : u32 {
    None = 0,
    Groups = 1u << 0,
    Object58 = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(PipelineSingleStep)

/// The texture user of every model's samplers: the manager's method told of the texture (OnModelTextureChanged)
struct ModelTextureUser : agl::TextureUser {
    agl::DelegateOfGame delegate;
};
static_assert(sizeof(ModelTextureUser) == 0x20);

/// What a model group is recorded as for the debug menu (agl's; one of the game's objects)
class GUEST_CLASS() ModelGroupRecord {
public:
    GUEST_VIRTUAL(0x8) void Delete();

    const void* pVtable;
};

/// The render pipelines' manager: the draw queue build every scheduler thread runs first, claiming work with the
/// pipelines' counters
struct RenderPipelineManager {
    /// An object to delete some frames later (f_80671760)
    struct Deletion {
        s32 kind = 0;            // +0x00: 0: a model group (f_80809730), 1: by its table's slot 1
        u32 frame = 0;           // +0x04: the frame it was given up in
        void* pObject = nullptr; // +0x08
    };
    static_assert(sizeof(Deletion) == 0x10);

    const void* pVirtuals = nullptr;              // +0x00: the image's
    u32 flags = 0;                                // +0x08: (0x3f when made) bit 7: the groups' order or list changed
    u8 reserved00c[4] = {};
    sead::PtrArray<RenderPipeline> allPipelines{};   // +0x10
    sead::PtrArray<RenderPipeline> newPipelines{};   // +0x20: into allPipelines at the next frame (f_806729d0)
    s32 pipelineCount = 0;                        // +0x30
    u8 reserved034[4] = {};
    RenderPipeline* const* ppPipelines = nullptr; // +0x38
    ModelMaterialListener* pMaterialListener = nullptr;   // +0x40: who hears of a material's new flags, or null
    u8 reserved048[8] = {};
    ModelInstanceListener* pInstanceListener = nullptr;   // +0x50: who hears of new instance sets and units, or null
    DynamicResolution dynamicResolution;          // +0x058
    f32 reserved088[3] = {};                      // (2, 0.03, 0.05: the dynamic resolution's; no reader in the game)
    u8 reserved094[4] = {};
    u32 nextGroupId = 0;                          // +0x98: the material groups' id counter (ModelGroup::AddNode)
    u32 instanceSerial = 0;                       // +0x9c: the next model instance's serial (shape block member 6)
    nn::os::MutexType pipelinesMutex;             // +0xa0: for newPipelines
    nn::os::MutexType groupsMutex;                // +0xc0
    sead::OffsetList<ModelGroup> groups{};        // +0xe0: every model group (ModelGroup::managerNode)
    sead::OffsetList<ModelGroup> endedGroups{};   // +0xf8: deleted at the next frame (f_80671640)
    sead::OffsetList<ModelGroup> endingGroups{};  // +0x110: those that follow a frame later
    sead::OffsetList<ModelGroup>* pEndList = nullptr;   // +0x128: the list a group goes to now (f_835b3130)
    const void* pGroupRecordsVirtuals = nullptr;  // +0x130: the image's, of the records' array
    sead::PtrArray<ModelGroupRecord> groupRecords{};   // +0x138: (none without a debug heap)
    nn::os::MutexType deletionsMutex;             // +0x148
    sead::Buffer<Deletion> deletions{};           // +0x168
    sead::PtrArray<Deletion> freeDeletions{};     // +0x178
    sead::PtrArray<Deletion> queuedDeletions{};   // +0x188
    f32 reserved198 = 0.0f;                       // (100 when made; no reader in the game)
    u32 groupOrder = 0;                           // +0x19c: what the groups are sorted by (1: their resource, 2: their time)
    u32 groupFilter = 0;                          // +0x1a0: which groups the menu's list has, bits
    u32 groupSerial = 0;                          // +0x1a4: the groups made (ModelGroup::serial)
    ModelTextureUser textureUser;                 // +0x1a8: told of a model's texture made anew (the models' samplers' listener)
    u64 reserved1c8 = 0;
    PipelineSingleStep singleSteps = PipelineSingleStep::None;  // +0x1d0: the claimed ones
    u32 reserved1d4 = 0;
    u32 resolutionDone = 0;                       // +0x1d8: the calc's steps, bit i: pipeline i's claimed or done
    u32 frameStarted = 0;                         // +0x1dc
    u32 frameDone = 0;                            // +0x1e0
    u32 reserved1e4 = 0;
    u32 viewsDone = 0;                            // +0x1e8
    u32 reserved1ec = 0;
    u32 viewsBegun = 0;                           // +0x1f0
    u32 biasStarted = 0;                          // +0x1f4
    u32 biasDone = 0;                             // +0x1f8
    u32 groupSortStarted = 0;                     // +0x1fc
    u32 groupSortDone = 0;                        // +0x200
    u32 reserved204 = 0;
    u32 visibleHeadsDone = 0;                     // +0x208
    u32 setupStarted = 0;                         // +0x20c: bit i: pipeline i's setup claimed
    u32 setupDone = 0;                            // +0x210: bit i: pipeline i's setup done
    u32 reserved214 = 0;
    u32 gatherDone = 0;                           // +0x218: bit i: pipeline i's queue sets gathered
    u32 reserved21c = 0;
    u32 stepsDone = 0;                            // +0x220: bit i: pipeline i's steps (its counter +0x3c7c) all taken (f_8007e200)
    u32 reserved224 = 0;
    u32 reserved228 = 0;
    u8 changeCountdown = 0;                       // +0x22c: 30 when the groups' order changed, then one less a frame (f_806729d0;
                                                  // nothing else reads it)
    u8 reserved22d[3] = {};

    /// Made in its memory: no pipelines, no groups
    void Construct();
    /// A group that ends (its destructor's first step): the listener told, the group out of the manager's lists and out of
    /// its pipeline's lists of the frame
    GUEST_REPLACE(render_pipeline_manager_group_end) void OnGroupEnd(ModelGroup* pGroup);

    /// One thread's run of the calc: the pipelines' frame and view starts, then the model groups and the cull. coreSlot:
    /// the core index's TLS slot.
    void RunCalcJobs(f32 frameStep, nn::os::TlsSlot coreSlot);
    /// One thread's run of the build: each unclaimed pipeline's setup; the queue sets it claims (the thread that
    /// completes a pipeline's sorts its list); then, until every pipeline is set up and gathered, the listed queues
    /// it claims finished and every pipeline's views updated. coreSlot: the core index's TLS slot.
    void BuildDrawQueues(nn::os::TlsSlot coreSlot);

    /// The wait between the build's passes (not ported: the engine sleeps a fraction of a frame)
    static void WaitForPipelines();
    /// The calc's waits (not ported: 20 us)
    static void WaitForCalc();
};
static_assert(NN_OFFSETOF(RenderPipelineManager, pipelineCount) == 0x30);
static_assert(NN_OFFSETOF(RenderPipelineManager, ppPipelines) == 0x38);
static_assert(NN_OFFSETOF(RenderPipelineManager, pMaterialListener) == 0x40);
static_assert(NN_OFFSETOF(RenderPipelineManager, pInstanceListener) == 0x50);
static_assert(NN_OFFSETOF(RenderPipelineManager, dynamicResolution) == 0x58);
static_assert(NN_OFFSETOF(RenderPipelineManager, nextGroupId) == 0x98);
static_assert(NN_OFFSETOF(RenderPipelineManager, groups) == 0xe0);
static_assert(NN_OFFSETOF(RenderPipelineManager, groupSerial) == 0x1a4);
static_assert(NN_OFFSETOF(RenderPipelineManager, textureUser) == 0x1a8);
static_assert(NN_OFFSETOF(RenderPipelineManager, instanceSerial) == 0x9c);
static_assert(NN_OFFSETOF(RenderPipelineManager, singleSteps) == 0x1d0);
static_assert(NN_OFFSETOF(RenderPipelineManager, visibleHeadsDone) == 0x208);
static_assert(NN_OFFSETOF(RenderPipelineManager, setupStarted) == 0x20c);
static_assert(NN_OFFSETOF(RenderPipelineManager, setupDone) == 0x210);
static_assert(NN_OFFSETOF(RenderPipelineManager, gatherDone) == 0x218);
static_assert(NN_OFFSETOF(RenderPipelineManager, stepsDone) == 0x220);
static_assert(sizeof(RenderPipelineManager) == 0x230);

/// The engine's manager
__attribute__((weak)) extern RenderPipelineManager* s_pPipelineManager;
inline RenderPipelineManager& GetPipelineManager() { return *s_pPipelineManager; }

/// The queue of pass `index` in a view's queue set (by the view's Flag54dc_Queue5)
u32 GetPassQueueIndex(s32 index, u16 viewFlags54dc);

/// The core index: the TLS slot's value - 1, or the core number when it holds none
u32 GetCoreIndex(nn::os::TlsSlot slot);
/// The TLS slot of the worker cores' index (an engine global; not ported)
__attribute__((weak)) extern const nn::os::TlsSlot s_CoreIndexSlot;

/// Calls pass `index` of the view (its entry on: the entry's key on its queue, the whole queue, the entry's out word:
/// the jobs recorded for the key, else the inline draw (DrawPassByKey)); returns the entry's on bit.
u32 CallViewPass(RmViewRecord& view, agl::JobHolder& holder, s32 index);

/// The records' sort, ascending by the unsigned sort key (fewer than 2: nothing)
void SortRecordsByKey(ShapeListRecord** ppRecords, s32 count);

/// A float as an unsigned integer, held to its range (not a number: 0)
u32 ConvertToU32Saturated(f32 value);

}  // namespace gsys
