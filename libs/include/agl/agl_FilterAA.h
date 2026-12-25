#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"

// agl's anti-aliasing filter (the frame filter's AA, agl::fx::FilterAA as the game names its parameters): FXAA drawn
// inline (with a reprojection of the last frame when two more textures are given), the picture through a half-size
// target, a third mode, or a delegate of the game's

namespace agl {

struct FilterAA;

/// What the filter draws from and into (frame_filter_draw's)
struct FilterAADrawArg {
    RenderBuffer* pTarget = nullptr;           // +0x00
    const Viewport* pViewport = nullptr;       // +0x08
    TextureSamplerData* pColor = nullptr;      // +0x10: the picture
    TextureSamplerData* pTextureA = nullptr;   // +0x18: the reprojection's (its slot 3)
    u8 historyIndex = 0;                       // +0x20: the reprojection's program set
    u8 pad21[7] = {};
    TextureSamplerData* pTextureB = nullptr;   // +0x28: the reprojection's (its slot 4); its size is the constant 0's
    u8 keepsHistory = 0;                       // +0x30: 1: DrawFrame reprojects from the view's history frame and
                                               // keeps the target's picture in it for the next frame
    u8 pad31[7] = {};
    DynamicTexture* pLuma = nullptr;           // +0x38: the luma texture when it is made outside (null: the filter makes it)
    const TextureData* pVelocity = nullptr;    // +0x40: the line map's history pass (its slot 2), when given
    f32 historyScale = 0.0f;                   // +0x48: the line map's constant 4 (it and its inverse)
};
static_assert(NN_OFFSETOF(FilterAADrawArg, historyIndex) == 0x20);
static_assert(NN_OFFSETOF(FilterAADrawArg, pTextureB) == 0x28);
static_assert(NN_OFFSETOF(FilterAADrawArg, keepsHistory) == 0x30);
static_assert(NN_OFFSETOF(FilterAADrawArg, pLuma) == 0x38);
static_assert(NN_OFFSETOF(FilterAADrawArg, historyScale) == 0x48);

/// What the delegate (Type_Custom) is given
struct FilterAACustomArg {
    FilterAA* pFilter = nullptr;               // +0x00
    DrawHolder* pHolder = nullptr;             // +0x08
    u32 viewSlot = 0;                          // +0x10
    u8 reserved14[0xc] = {};
    RenderBuffer* pTarget = nullptr;           // +0x20
    const Viewport* pViewport = nullptr;       // +0x28
    TextureSamplerData* pColor = nullptr;      // +0x30
    TextureSamplerData* pTextureA = nullptr;   // +0x38
    TextureSamplerData* pTextureB = nullptr;   // +0x40
    u8 historyIndex = 0;                       // +0x48
};
static_assert(NN_OFFSETOF(FilterAACustomArg, pTarget) == 0x20);
static_assert(NN_OFFSETOF(FilterAACustomArg, historyIndex) == 0x48);

/// The delegate's object (a game class; only its first virtual is called)
struct GUEST_CLASS() FilterAACustom {
    GUEST_VIRTUAL(0x0) void Draw(FilterAACustomArg& arg);
};

/// A frame of the line map's history (0x200 bytes)
struct FilterAAHistory {
    TextureSamplerData sampler;                // +0x000
    TextureData texture;                       // +0x0f8
    u8 reserved1b8[0x1f8 - 0x1b8] = {};
    u8 isValid = 0;                            // +0x1f8: drawn once
    u8 reserved1f9[7] = {};
};
static_assert(NN_OFFSETOF(FilterAAHistory, texture) == 0xf8);
static_assert(NN_OFFSETOF(FilterAAHistory, isValid) == 0x1f8);
static_assert(sizeof(FilterAAHistory) == 0x200);

/// FilterAAView::flags
enum class FilterAAViewFlag : u32 {
    None = 0,
    DoubleHistory = 1u << 0,   // the line map's constant 3 is 2 (else 1)
};
NN_UTIL_ENUM_FLAGS(FilterAAViewFlag)

/// A view's part of the filter (0xc00 bytes)
struct FilterAAView {
    static constexpr s32 HistoryCount = 2;

    u8 isOn = 0;                               // +0x000
    u8 pad001[7] = {};
    RenderBuffer buffer;                       // +0x008: the luma target's
    RenderTargetColor target;                  // +0x070: the luma target
    u8 reserved150[0x178 - 0x150] = {};
    RenderTargetDepth depthTarget;             // +0x178: the line map's stencil
    TextureSamplerData colorSampler;           // +0x280: the picture
    TextureSamplerData lumaSampler;            // +0x378: the luma (or the primitive texture 2)
    FilterAAHistory history[HistoryCount];     // +0x470: the line map's
    u32 historyCount = 0;                      // +0x870
    u32 historyIndex = 0;                      // +0x874: the frame's
    u8 reserved878[8] = {};
    f32 projection[4][4] = {};                 // +0x880: the reprojection's
    f32 view[3][4] = {};                       // +0x8c0
    f32 lastProjection[4][4] = {};             // +0x8f0
    f32 lastView[3][4] = {};                   // +0x930
    DrawState drawState;                       // +0x960
    FilterAAViewFlag flags = FilterAAViewFlag::None;                             // +0x9d4: Flag_*
    u8 reserved9d8[0x10] = {};
    TextureData lineCounts;                    // +0x9e8: the line map's (an image of its compute passes)
    u8 reservedaa8[0x40] = {};
    UniformBlock lineConstants;                // +0xae8: the line map's constants 0..5, for its compute passes
    ShaderStorageBlock lineArguments;          // +0xb70: the blend pass's indirect dispatch
};
static_assert(NN_OFFSETOF(FilterAAView, target) == 0x70);
static_assert(NN_OFFSETOF(FilterAAView, colorSampler) == 0x280);
static_assert(NN_OFFSETOF(FilterAAView, lumaSampler) == 0x378);
static_assert(NN_OFFSETOF(FilterAAView, projection) == 0x880);
static_assert(NN_OFFSETOF(FilterAAView, lastView) == 0x930);
static_assert(NN_OFFSETOF(FilterAAView, depthTarget) == 0x178);
static_assert(NN_OFFSETOF(FilterAAView, history) == 0x470);
static_assert(NN_OFFSETOF(FilterAAView, historyIndex) == 0x874);
static_assert(NN_OFFSETOF(FilterAAView, drawState) == 0x960);
static_assert(NN_OFFSETOF(FilterAAView, flags) == 0x9d4);
static_assert(NN_OFFSETOF(FilterAAView, lineCounts) == 0x9e8);
static_assert(NN_OFFSETOF(FilterAAView, lineConstants) == 0xae8);
static_assert(NN_OFFSETOF(FilterAAView, lineArguments) == 0xb70);
static_assert(sizeof(FilterAAView) == 0xc00);

struct FilterAA {
    enum class Type : s32 {
        Fxaa = 0,
        Reduce = 1,      // through a texture of half the size
        LineMap = 2,     // the game's line map (edges, weights, a blend; compute or pixel passes)
        Custom = 3,      // the delegate +0xa28
    };
    static constexpr s32 QualityCount = 7;
    static constexpr u32 DepthMode_None = 7;

    u8 reserved000[0x1c0] = {};
    const ShaderProgram* pLumaPrograms[2] = {};                   // +0x1c0: by quality above 4 (or asked)
    const ShaderProgram* pFxaaPrograms[2][2][QualityCount] = {};  // +0x1d0: by luma, amount below 1, quality
    const ShaderProgram* pReprojectPrograms[2][2][2][QualityCount] = {};   // +0x2b0: by luma, history, amount below 1, quality
    const ShaderProgram* pVariantPrograms[2][QualityCount][3] = {};   // +0x470: by luma, quality, variant - 1
    const ShaderProgram* pLineEdgePrograms[2][2] = {};     // +0x5c0: by stencil from depth, stencil
    const ShaderProgram* pLineWeightPrograms[4] = {};      // +0x5e0: by weightPreset
    u8 reserved600[0x20] = {};
    const ShaderProgram* pLineResolveProgram = nullptr;    // +0x620
    const ShaderProgram* pLineHistoryPrograms[2] = {};     // +0x628: by a velocity texture
    const ShaderProgram* pLineEdgeComputePrograms[2] = {};    // +0x638: by lineFormat
    const ShaderProgram* pLineWeightComputePrograms[4][2] = {};   // +0x648: by weightPreset, lineFormat
    u8 reserved688[0x40] = {};
    const ShaderProgram* pLineResolveComputeProgram = nullptr;   // +0x6c8
    const ShaderProgram* pLineArgumentsProgram = nullptr;   // +0x6d0
    u8 reserved6d8[0x748 - 0x6d8] = {};
    Type type = Type::Fxaa;            // +0x748 (the parameters below are 0x20 apart)
    u8 reserved74c[0x1c] = {};
    u8 isOn = 0;                       // +0x768
    u8 reserved769[0x1f] = {};
    u32 preset = 0;                    // +0x788: below 3, the edge constants' scale
    u8 reserved78c[0x1c] = {};
    s32 quality = 0;                   // +0x7a8
    u8 reserved7ac[0x1c] = {};
    f32 subpixel = 0.0f;               // +0x7c8: subpix_param
    u8 reserved7cc[0x1c] = {};
    u32 maxSpan = 0;                   // +0x7e8: max_span, the blur's largest radius (its bits: 3.0)
    u8 reserved7ec[0x1c] = {};
    f32 spanMultiply = 0.0f;           // +0x808: span_multiply; the constant is 1 / (8 x it)
    u8 reserved80c[0x1c] = {};
    f32 spanMinimum = 0.0f;            // +0x828: span_minimum, the blur's least radius; the constant is 0.1 x it
    u8 reserved82c[0x1c] = {};
    u8 reprojects = 0;                 // +0x848: with both of the reprojection's textures
    u8 reserved849[0x1f] = {};
    f32 reprojectScale = 0.0f;         // +0x868: the constant 0's is sqrt(2) / it
    u8 reserved86c[0x1c] = {};
    s32 lineHistory = 0;               // +0x888: 1: the line map blends with the last frames
    u8 reserved88c[0x1c] = {};
    u32 lineLumaPreset = 0;            // +0x8a8: below 3, the luma pass's edge constants
    u8 reserved8ac[0x1c] = {};
    u32 lineThresholdPreset = 0;       // +0x8c8: below 3, the tables; else the two below
    u8 reserved8cc[0x1c] = {};
    f32 lineThreshold = 0.0f;          // +0x8e8
    u8 reserved8ec[0x1c] = {};
    u32 lineContrast = 0;              // +0x908 (passed on as its bits)
    u8 reserved90c[0x1c] = {};
    s32 lineWeightPreset = 0;          // +0x928: above 3 means 0
    u8 reserved92c[0x1c] = {};
    u32 lineVelocityPenaltyScale = 0;   // +0x948: smaa_velocity_penalty_scale, the constant 5's third (its bits)
    u8 reserved94c[0x1c] = {};
    u32 depthMode = DepthMode_None;    // +0x968: below 7, the depth test's function - 1
    u8 reserved96c[0x1c] = {};
    f32 depthValue = 0.0f;             // +0x988: the constant 11's with a depth test
    u8 reserved98c[4] = {};
    f32 lumaCoeffs[2] = {};            // +0x990: red's and green's part of the luma
    u32 lumaCoeffBlue = 0;             // +0x998: blue's (its bits)
    u8 reserved99c[4] = {};
    f32 amount = 0.0f;                 // +0x9a0: 0 or less: the picture is copied
    u8 reserved9a4[0xa28 - 0x9a4] = {};
    FilterAACustom* pCustom = nullptr; // +0xa28
    u32 variant = 0;                   // +0xa30: 0: the FXAA programs, else pVariantPrograms
    u8 reserveda34[4] = {};
    u8 lumaFormat = 0;                 // +0xa38: the luma texture's (its desc +0x28; the format is 1)
    u8 isGamma = 0;                    // +0xa39: the constant 7 is 1 / 2.2 (else 1)
    u8 resizes = 0;                    // +0xa3a: drawn at the picture's size, then over the target
    u8 hasLuma = 0;                    // +0xa3b: the luma is drawn first (with the luma programs)
    u8 lineCompute = 0;                // +0xa3c: the line map's edges and weights by compute
    u8 lineFormat = 0;                 // +0xa3d: the line map's compute programs and its edge storage's format
    u8 lineIndirect = 0;               // +0xa3e: the weights dispatched from the arguments the edges wrote
    u8 lineResolveCompute = 0;         // +0xa3f: the blend by compute
    u8 lineStencil = 0;                // +0xa40: the pixel passes through a stencil
    u8 lineStencilFromDepth = 0;       // +0xa41
    u8 reserveda42[6] = {};
    u32 viewCount = 0;                 // +0xa48: a slot at or past it takes view 0
    u8 reserveda4c[4] = {};
    FilterAAView* pViews = nullptr;    // +0xa50
    u8 reserveda58[0xbd8 - 0xa58] = {};
    TextureSamplerData areaSampler;    // +0xbd8: the line map's weight tables
    TextureSamplerData searchSampler;  // +0xcd0

    /// The filter over the picture into the target (agl_filter_aa_draw)
    GUEST_REPLACE(agl_filter_aa_draw) void Draw(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg);
    /// The frame filter's draw (frame_filter_draw): Draw, and with keepsHistory, the reprojection's second texture the
    /// view's history frame (none for the line map), the target's picture copied into that frame after it
    GUEST_REPLACE(frame_filter_draw) void DrawFrame(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg);
    /// The picture through a texture of half its size, then both into the target (agl_filter_aa_draw_reduce)
    GUEST_REPLACE(agl_filter_aa_draw_reduce) void DrawReduce(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg);
    /// The game's line map: edges, weights and the blend (agl_filter_aa_draw_line_map)
    GUEST_REPLACE(agl_filter_aa_draw_line_map) void DrawLineMap(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg);
    /// The view's history frame for the frame index, its texture made again at the size (agl_filter_aa_history_get)
    GUEST_CALL(agl_filter_aa_history_get) FilterAAHistory* GetHistory(u32 viewSlot, u32 index, u32 format, const f32* pSize);
    /// The luma of the picture into the bound target (agl_filter_aa_luma_draw)
    GUEST_REPLACE(agl_filter_aa_luma_draw) void DrawLuma(DrawHolder& holder, TextureSamplerData& color, const f32* pSize, s32 quality, u32 isAsked,
                                                         const nn::util::Float4& edge, const nn::util::Float4& settings) const;

    FilterAAView& GetView(u32 viewSlot) const { return pViews[viewSlot < viewCount ? viewSlot : 0]; }

private:
    void DrawFxaa(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg);
    /// The luma pass with the line map's edge constants (f_83611c70)
    void DrawLumaOfPreset(DrawHolder& holder, TextureSamplerData& color, const f32* pSize, u32 preset) const;
};
static_assert(NN_OFFSETOF(FilterAA, pLumaPrograms) == 0x1c0);
static_assert(NN_OFFSETOF(FilterAA, pFxaaPrograms) == 0x1d0);
static_assert(NN_OFFSETOF(FilterAA, pReprojectPrograms) == 0x2b0);
static_assert(NN_OFFSETOF(FilterAA, pVariantPrograms) == 0x470);
static_assert(NN_OFFSETOF(FilterAA, type) == 0x748);
static_assert(NN_OFFSETOF(FilterAA, isOn) == 0x768);
static_assert(NN_OFFSETOF(FilterAA, quality) == 0x7a8);
static_assert(NN_OFFSETOF(FilterAA, reprojects) == 0x848);
static_assert(NN_OFFSETOF(FilterAA, reprojectScale) == 0x868);
static_assert(NN_OFFSETOF(FilterAA, depthMode) == 0x968);
static_assert(NN_OFFSETOF(FilterAA, lumaCoeffs) == 0x990);
static_assert(NN_OFFSETOF(FilterAA, amount) == 0x9a0);
static_assert(NN_OFFSETOF(FilterAA, pCustom) == 0xa28);
static_assert(NN_OFFSETOF(FilterAA, hasLuma) == 0xa3b);
static_assert(NN_OFFSETOF(FilterAA, pViews) == 0xa50);
static_assert(NN_OFFSETOF(FilterAA, pLineWeightPrograms) == 0x5e0);
static_assert(NN_OFFSETOF(FilterAA, pLineResolveProgram) == 0x620);
static_assert(NN_OFFSETOF(FilterAA, pLineArgumentsProgram) == 0x6d0);
static_assert(NN_OFFSETOF(FilterAA, lineHistory) == 0x888);
static_assert(NN_OFFSETOF(FilterAA, lineVelocityPenaltyScale) == 0x948);
static_assert(NN_OFFSETOF(FilterAA, lineStencilFromDepth) == 0xa41);
static_assert(NN_OFFSETOF(FilterAA, areaSampler) == 0xbd8);
static_assert(NN_OFFSETOF(FilterAA, searchSampler) == 0xcd0);
static_assert(sizeof(FilterAA) == 0xdc8);

}  // namespace agl
