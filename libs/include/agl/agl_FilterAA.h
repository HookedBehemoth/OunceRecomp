#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_Draw.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "nn/types.h"

// agl's anti-aliasing filter (the frame filter's AA, agl::fx::FilterAA as the game names its parameters): FXAA drawn
// inline (with a reprojection of the last frame when two more textures are given), the picture through a half-size
// target, a third mode, or a delegate of the game's

namespace agl {

struct FilterAA;

/// What the filter draws from and into (frame_filter_draw's)
struct FilterAADrawArg {
    RenderBuffer* pTarget = nullptr;           // +0x00
    Viewport* pViewport = nullptr;             // +0x08
    TextureSamplerData* pColor = nullptr;      // +0x10: the picture
    TextureSamplerData* pTextureA = nullptr;   // +0x18: the reprojection's (its slot 3)
    u8 historyIndex = 0;                       // +0x20: the reprojection's program set
    u8 pad21[7] = {};
    TextureSamplerData* pTextureB = nullptr;   // +0x28: the reprojection's (its slot 4); its size is the constant 0's
    u8 reserved30[8] = {};
    DynamicTexture* pLuma = nullptr;           // +0x38: the luma texture when it is made outside (null: the filter makes it)
};
static_assert(NN_OFFSETOF(FilterAADrawArg, historyIndex) == 0x20);
static_assert(NN_OFFSETOF(FilterAADrawArg, pTextureB) == 0x28);
static_assert(NN_OFFSETOF(FilterAADrawArg, pLuma) == 0x38);

/// What the delegate (Type_Custom) is given
struct FilterAACustomArg {
    FilterAA* pFilter = nullptr;               // +0x00
    DrawHolder* pHolder = nullptr;             // +0x08
    u32 viewSlot = 0;                          // +0x10
    u8 reserved14[0xc] = {};
    RenderBuffer* pTarget = nullptr;           // +0x20
    Viewport* pViewport = nullptr;             // +0x28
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

/// A view's part of the filter (0xc00 bytes)
struct FilterAAView {
    u8 isOn = 0;                               // +0x000
    u8 pad001[7] = {};
    RenderBuffer buffer;                       // +0x008: the luma target's
    RenderTargetColor target;                  // +0x070: the luma target
    u8 reserved150[0x280 - 0x150] = {};
    TextureSamplerData colorSampler;           // +0x280: the picture
    TextureSamplerData lumaSampler;            // +0x378: the luma (or the primitive texture 2)
    u8 reserved470[0x880 - 0x470] = {};
    f32 projection[4][4] = {};                 // +0x880: the reprojection's
    f32 view[3][4] = {};                       // +0x8c0
    f32 lastProjection[4][4] = {};             // +0x8f0
    f32 lastView[3][4] = {};                   // +0x930
    DrawState drawState;                       // +0x960
    u8 reserved9d4[0xc00 - 0x9d4] = {};
};
static_assert(NN_OFFSETOF(FilterAAView, target) == 0x70);
static_assert(NN_OFFSETOF(FilterAAView, colorSampler) == 0x280);
static_assert(NN_OFFSETOF(FilterAAView, lumaSampler) == 0x378);
static_assert(NN_OFFSETOF(FilterAAView, projection) == 0x880);
static_assert(NN_OFFSETOF(FilterAAView, lastView) == 0x930);
static_assert(NN_OFFSETOF(FilterAAView, drawState) == 0x960);
static_assert(sizeof(FilterAAView) == 0xc00);

struct FilterAA {
    enum class Type : s32 {
        Fxaa = 0,
        Reduce = 1,      // through a texture of half the size
        Mode2 = 2,       // (meaning U)
        Custom = 3,      // the delegate +0xa28
    };
    static constexpr s32 QualityCount = 7;
    static constexpr u32 DepthMode_None = 7;

    u8 reserved000[0x1c0] = {};
    const ShaderProgram* pLumaPrograms[2] = {};                   // +0x1c0: by quality above 4 (or asked)
    const ShaderProgram* pFxaaPrograms[2][2][QualityCount] = {};  // +0x1d0: by luma, amount below 1, quality
    const ShaderProgram* pReprojectPrograms[2][2][2][QualityCount] = {};   // +0x2b0: by luma, history, amount below 1, quality
    const ShaderProgram* pVariantPrograms[2][QualityCount][3] = {};   // +0x470: by luma, quality, variant - 1
    u8 reserved5c0[0x748 - 0x5c0] = {};
    Type type = Type::Fxaa;            // +0x748 (the parameters below are 0x20 apart)
    u8 reserved74c[0x1c] = {};
    u8 isOn = 0;                       // +0x768
    u8 reserved769[0x1f] = {};
    u32 preset = 0;                    // +0x788: below 3, the edge constants' scale
    u8 reserved78c[0x1c] = {};
    s32 quality = 0;                   // +0x7a8
    u8 reserved7ac[0x1c] = {};
    f32 subpixel = 0.0f;               // +0x7c8 (the names of these four are guesses)
    u8 reserved7cc[0x1c] = {};
    u32 value7e8 = 0;                  // +0x7e8: passed on as its bits
    u8 reserved7ec[0x1c] = {};
    f32 edgeSpan = 0.0f;               // +0x808: the constant is 1 / (8 x it)
    u8 reserved80c[0x1c] = {};
    f32 edgeScale = 0.0f;              // +0x828: the constant is 0.1 x it
    u8 reserved82c[0x1c] = {};
    u8 reprojects = 0;                 // +0x848: with both of the reprojection's textures
    u8 reserved849[0x1f] = {};
    f32 reprojectScale = 0.0f;         // +0x868: the constant 0's is sqrt(2) / it
    u8 reserved86c[0xfc] = {};
    u32 depthMode = DepthMode_None;    // +0x968: below 7, the depth test's function - 1
    u8 reserved96c[0x1c] = {};
    f32 depthValue = 0.0f;             // +0x988: the constant 11's with a depth test
    u8 reserved98c[4] = {};
    f32 values990[2] = {};             // +0x990: the constant 3's
    u32 value998 = 0;                  // +0x998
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
    u8 reserveda3c[0xc] = {};
    u32 viewCount = 0;                 // +0xa48: a slot at or past it takes view 0
    u8 reserveda4c[4] = {};
    FilterAAView* pViews = nullptr;    // +0xa50

    /// The filter over the picture into the target (agl_filter_aa_draw)
    GUEST_REPLACE(agl_filter_aa_draw) void Draw(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg);
    /// The picture through a texture of half its size, then both into the target (agl_filter_aa_draw_reduce)
    GUEST_REPLACE(agl_filter_aa_draw_reduce) void DrawReduce(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg);
    /// The third mode (agl_filter_aa_draw_mode2)
    GUEST_CALL(agl_filter_aa_draw_mode2) void DrawMode2(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg);
    /// The luma of the picture into the bound target (agl_filter_aa_luma_draw)
    GUEST_REPLACE(agl_filter_aa_luma_draw) void DrawLuma(DrawHolder& holder, TextureSamplerData& color, const f32* pSize, s32 quality, u32 isAsked,
                                                         const f32* pEdge, const f32* pSettings) const;

    FilterAAView& GetView(u32 viewSlot) const { return pViews[viewSlot < viewCount ? viewSlot : 0]; }

private:
    void DrawFxaa(DrawHolder& holder, u32 viewSlot, const FilterAADrawArg& arg);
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
static_assert(NN_OFFSETOF(FilterAA, values990) == 0x990);
static_assert(NN_OFFSETOF(FilterAA, amount) == 0x9a0);
static_assert(NN_OFFSETOF(FilterAA, pCustom) == 0xa28);
static_assert(NN_OFFSETOF(FilterAA, hasLuma) == 0xa3b);
static_assert(NN_OFFSETOF(FilterAA, pViews) == 0xa50);

}  // namespace agl
