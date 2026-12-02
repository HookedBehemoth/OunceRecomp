#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_ParameterIO.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/types.h"

// The gates of a view's depth of field and bloom: whether the stage runs, which version of it, and what it is given.
// The stages themselves draw and are not ported. Offsets are the engine's; spans nobody reads are reserved.

namespace gsys {

/// A texture as the stages hold it (engine layout over the fields read)
struct PostTexture {
    u8 reserved00[0xb8] = {};
    u8 format = 0;                       // +0xb8
};
static_assert(NN_OFFSETOF(PostTexture, format) == 0xb8);

/// A target's texture, as the stages sample it
inline const ShadowViewSource& GetTargetTexture(const agl::RenderTarget& target) {
    return *static_cast<const ShadowViewSource*>(target.GetTexture());
}

// ---- Depth of field ---------------------------------------------------------------------------------------------

struct DofViewParam {
    ShadowTextureSampler color;          // +0x000: the color target
    ShadowTextureSampler texture;        // +0x0f8: the texture the stage is given
    u8 reserved1f0[0x758 - 0x1f0] = {};
};
static_assert(sizeof(DofViewParam) == 0x758);

/// What the first version's draw takes (filled by InitDraw)
struct DofDraw {
    u32 view = 0;                        // +0x00
    u32 unk04 = 1;                       // +0x04
    DofViewParam* pParam = nullptr;      // +0x08
    const void* pContext = nullptr;      // +0x10
    const agl::RenderBuffer* pBuffer = nullptr;   // +0x18
    f32 nearZ = 0.0f;                    // +0x20
    f32 farZ = 0.0f;                     // +0x24
    s32 width = 0;                       // +0x28: the color target's, 1 and up
    s32 height = 0;                      // +0x2c
    u8 flagA = 0;                        // +0x30: the stage's draw flags
    u8 flagB = 0;                        // +0x31
    u8 flagC = 0;                        // +0x32
    u8 reserved33[5] = {};
};
static_assert(NN_OFFSETOF(DofDraw, nearZ) == 0x20);
static_assert(NN_OFFSETOF(DofDraw, flagA) == 0x30);
static_assert(sizeof(DofDraw) == 0x38);

/// Two textures the passes of the other version ping-pong between (sead's ring buffer of two)
struct DofTexturePair {
    virtual ~DofTexturePair() = default;

    /// The texture the pass before wrote
    agl::TextureData* GetOther() const { return textures[1 - current]; }
    /// The texture the next pass writes
    agl::TextureData* GetCurrent() const { return textures[current]; }
    void Swap() { current = 1 - current; }

    agl::TextureData* textures[2] = {};  // +0x08
    s32 current = 0;                     // +0x18
};
static_assert(NN_OFFSETOF(DofTexturePair, textures) == 0x8);
static_assert(NN_OFFSETOF(DofTexturePair, current) == 0x18);

/// What the other version's passes take of a view
struct DofOtherViewParam {
    ShadowTextureSampler color;          // +0x000
    ShadowTextureSampler depth;          // +0x0f8
    ShadowTextureSampler tiles;          // +0x1f0: the source of the tile passes, then the tiles
    ShadowTextureSampler nearCoc;        // +0x2e8
    ShadowTextureSampler farCoc;         // +0x3e0
    agl::utl::Parameter<f32> fNumber;    // +0x4d8
    agl::utl::Parameter<f32> aperture;   // +0x4f8: in mm
    agl::utl::Parameter<f32> focus;      // +0x518
    agl::utl::Parameter<f32> unk538;
    agl::utl::Parameter<f32> unk558;
};
static_assert(sizeof(DofOtherViewParam) == 0x578);
static_assert(NN_OFFSETOF(DofOtherViewParam, farCoc) == 0x3e0);
static_assert(NN_OFFSETOF(DofOtherViewParam, focus) == 0x518);

/// The lens as the map's and the composite's programs take it
struct DofLensUniform {
    f32 cocScale = 0.0f;                 // +0x00
    f32 focus = 0.0f;                    // +0x04
    f32 unk08 = 0.0f;                    // +0x08: the view's unk538
    f32 unk0c = 0.0f;                    // +0x0c: the view's unk558
    f32 invMaxCoc = 0.0f;                // +0x10
    f32 unk14[3] = {};
    f32 size[2] = {};                    // +0x20: the color target's (the map: its reciprocal)
    f32 firstZ = 0.0f;                   // +0x28
    f32 zRatio = 0.0f;                   // +0x2c
};
static_assert(sizeof(DofLensUniform) == 0x30);

/// The other version of the depth of field: circle of confusion maps, tile maxima, two blurs, the composite
struct DofOther {
    static constexpr u32 Quality_Custom = 3;

    void Draw(agl::JobHolder& holder, u32 view, const agl::RenderBuffer& buffer, bool flipDepth, f32 nearZ, f32 farZ);

    u8 reserved00[8] = {};
    u32 viewParamCount = 0;              // +0x08: a view at or past it takes the first
    u8 reserved0c[4] = {};
    DofOtherViewParam* pViewParams = nullptr;    // +0x10
    u8 reserved18[0x18] = {};
    u8 perView = 0;                      // +0x30: 0: every view takes the first view's lens
    u8 reserved31[0x1f] = {};
    u32 quality = 0;                     // +0x50: 0..2, or Quality_Custom
    u8 reserved54[4] = {};
    s32 customBlurSize = 0;              // +0x58: the kernel's side
    s32 customFillSize = 0;              // +0x5c
    u8 reserved60[0x18] = {};
    u8 useNear = 0;                      // +0x78: the near field is blurred
    u8 reserved79[7] = {};
    f32 maxCoc = 0.0f;                   // +0x80
    f32 apertureScale = 0.0f;            // +0x84
    s32 bladeCount = 0;                  // +0x88
    f32 scale = 0.0f;                    // +0x8c: the passes' size over the color target's
    f32 radius = 0.0f;                   // +0x90
    s32 tileLevelCount = 0;              // +0x94: the halvings of the tile map
    f32 unk98 = 0.0f;
    u8 useTiledCache = 0;                // +0x9c: 1
    u8 reserved9d[3] = {};
    s32 visualize = 0;                   // +0xa0: the program's VISUALIZE: 0..3

private:
    DofOtherViewParam& GetViewParam(u32 view) { return pViewParams[view < viewParamCount ? view : 0]; }
    DofOtherViewParam& GetLensParam(u32 view) { return GetViewParam(perView != 0 ? view : 0); }
    DofLensUniform MakeLensUniform(u32 view, f32 first, f32 second);

    // The passes (gsys_DofPasses.cpp): the maps, a tile reduction, the tiles' blur by a direction, a blur or the fill
    // after it, the composite
    void DrawCocMap(agl::JobHolder& holder, u32 view, const agl::RenderBuffer& buffer, DofTexturePair& nearCoc,
                    DofTexturePair& farCoc, DofTexturePair& cocMap, f32 first, f32 second);
    void DrawTileReduce(agl::JobHolder& holder, u32 view, agl::TextureData* pTarget, agl::TextureData* pSource);
    void DrawTileBlur(agl::JobHolder& holder, u32 view, agl::TextureData* pTarget, agl::TextureData* pSource, f32 dx, f32 dy);
    void DrawTilePass(agl::JobHolder& holder, u32 view, const agl::ShaderProgram& program, const agl::TextureData& source,
                      f32 dx, f32 dy);
    void DrawBlur(agl::JobHolder& holder, u32 view, DofTexturePair& nearCoc, DofTexturePair& farCoc, DofTexturePair& cocMap,
                  agl::TextureData* pTiles, s32 size, bool fill);
    void DrawComposite(agl::JobHolder& holder, u32 view, const agl::RenderBuffer& buffer, const DofTexturePair& nearCoc,
                       const DofTexturePair& farCoc, f32 first, f32 second);
};
static_assert(NN_OFFSETOF(DofOther, perView) == 0x30);
static_assert(NN_OFFSETOF(DofOther, quality) == 0x50);
static_assert(NN_OFFSETOF(DofOther, useNear) == 0x78);
static_assert(NN_OFFSETOF(DofOther, scale) == 0x8c);
static_assert(NN_OFFSETOF(DofOther, tileLevelCount) == 0x94);
static_assert(NN_OFFSETOF(DofOther, useTiledCache) == 0x9c);
static_assert(NN_OFFSETOF(DofOther, visualize) == 0xa0);

struct DofStage {
    static constexpr s32 Type_Final = 0;
    static constexpr s32 Type_Other = 1;

    /// Draws the view's depth of field, when it is on for it. The flags' bit 0 counts.
    void Draw(agl::JobHolder& holder, u32 view, const agl::RenderBuffer& buffer, const ShadowViewSource* pTexture, u32 unkFlagA,
              u32 unkFlagB, u32 unkFlagC, f32 nearZ, f32 farZ);

    u8 reserved0000[8] = {};
    u32 viewMask = 0;                    // +0x0008: bit v: on for view v
    u8 reserved000c[0xc] = {};
    u32 contextMask = 0;                 // +0x0018: view & it is the view's context
    u8 reserved001c[0x59c] = {};
    u32 viewParamCount = 0;              // +0x05b8: a view at or past it takes the first
    u8 reserved05bc[4] = {};
    DofViewParam* pViewParams = nullptr;   // +0x05c0
    u32 contextCount = 0;                // +0x05c8: a context at or past it takes the first
    u8 reserved05cc[4] = {};
    void* const* ppContexts = nullptr;   // +0x05d0
    u8 reserved05d8[0x1e8] = {};
    s32 type = 0;                        // +0x07c0: Type_*; any other draws nothing
    u8 reserved07c4[0x91c] = {};
    u8 enabled = 0;                      // +0x10e0: 1
    u8 reserved10e1[0x197] = {};
    DofOther other;                      // +0x1278

private:
    /// What the first version's draw takes, the view's samplers on the depth target and the texture
    static void InitDraw(DofDraw* pDraw, u32 view, DofViewParam& param, void* pContext, const agl::RenderBuffer& buffer,
                         const ShadowViewSource& texture, bool flagA, bool flagB, bool flagC, f32 nearZ, f32 farZ);
    // Engine function, not ported
    void DrawFinal(agl::JobHolder& holder, const DofDraw& draw);
};
static_assert(NN_OFFSETOF(DofStage, viewMask) == 0x8);
static_assert(NN_OFFSETOF(DofStage, contextMask) == 0x18);
static_assert(NN_OFFSETOF(DofStage, viewParamCount) == 0x5b8);
static_assert(NN_OFFSETOF(DofStage, ppContexts) == 0x5d0);
static_assert(NN_OFFSETOF(DofStage, type) == 0x7c0);
static_assert(NN_OFFSETOF(DofStage, enabled) == 0x10e0);
static_assert(NN_OFFSETOF(DofStage, other) == 0x1278);

// ---- Bloom --------------------------------------------------------------------------------------------------------

/// What the bloom's draws take (0x38 bytes)
struct BloomDrawArg {
    const agl::RenderBuffer* pBuffer = nullptr;   // +0x00
    u64 unk08 = 0;                       // +0x08: the view's +0x528
    u64 unk10 = 0;                       // +0x10
    const PostTexture* pTexture = nullptr;       // +0x18
    u8 isOtherFormat = 0;                // +0x20: 1 with a texture whose format is not one of 0x5a..0x5e
    u8 reserved21[7] = {};
    const void* pBufferInfo = nullptr;   // +0x28: the buffer's color target's texture
    const void* pLightShaft = nullptr;   // +0x30: the light shaft's target; null: not drawn over it
};
static_assert(sizeof(BloomDrawArg) == 0x38);

/// The view the bloom is drawn for (engine layout over the fields read)
struct BloomView {
    u8 reserved000[8] = {};
    u8 index = 0;                        // +0x008
    u8 reserved009[0x517] = {};
    const agl::RenderBuffer* pBuffer = nullptr;   // +0x520
    u64 unk528 = 0;                      // +0x528
};
static_assert(NN_OFFSETOF(BloomView, pBuffer) == 0x520);
static_assert(NN_OFFSETOF(BloomView, unk528) == 0x528);

struct BloomContext {
    u8 reserved000[0x590] = {};
    u8 useLightShaft = 0;                // +0x590: 1
};

/// The bloom's object
struct Bloom {
    u8 reserved000[8] = {};
    u32 viewMask = 0;                    // +0x008: bit v: on for view v
    u8 reserved00c[0xc] = {};
    u32 contextMask = 0;                 // +0x018
    u8 reserved01c[0x5f4] = {};
    u32 contextCount = 0;                // +0x610: a context at or past it takes the first
    u8 reserved614[4] = {};
    const BloomContext* const* ppContexts = nullptr;   // +0x618
    u8 reserved620[0x1e8] = {};
    u8 enabled = 0;                      // +0x808: 1

    /// The draw, with the detection or without (engine function, not ported)
    void DrawPass(agl::JobHolder& holder, u32 view, const BloomDrawArg& arg, u32 detect);
};
static_assert(NN_OFFSETOF(BloomContext, useLightShaft) == 0x590);
static_assert(NN_OFFSETOF(Bloom, contextCount) == 0x610);
static_assert(NN_OFFSETOF(Bloom, enabled) == 0x808);

/// The light shaft's object
struct LightShaftContext {
    u8 reserved00[0x18] = {};
    u8 enabled = 0;                      // +0x18: 1
};
struct LightShaftTarget {
    u8 reserved000[0x430] = {};
};
struct LightShaftView {
    u8 reserved0000[0x12b4] = {};
    s32 current = 0;                     // +0x12b4: the current target
    u8 reserved12b8[0x138] = {};

    /// Target k begins at +0x430 * k; what the bloom takes lies 0x1f8 into it.
    const u8* GetCurrentTarget() const { return reinterpret_cast<const u8*>(this) + sizeof(LightShaftTarget) * current + 0x1f8; }
};
struct LightShaft {
    u8 reserved000[0x18] = {};
    u32 contextMask = 0;                 // +0x018
    u8 reserved01c[0x2c4] = {};
    u32 viewCount = 0;                   // +0x2e0: a view at or past it takes the first
    u8 reserved2e4[4] = {};
    const LightShaftView* pViews = nullptr;   // +0x2e8
    u32 contextCount = 0;                // +0x2f0
    u8 reserved2f4[4] = {};
    const LightShaftContext* const* ppContexts = nullptr;   // +0x2f8
};
static_assert(sizeof(LightShaftView) == 0x13f0);
static_assert(NN_OFFSETOF(LightShaftView, current) == 0x12b4);
static_assert(NN_OFFSETOF(LightShaft, viewCount) == 0x2e0);
static_assert(NN_OFFSETOF(LightShaft, ppContexts) == 0x2f8);

struct PostStageOptions {
    u8 reserved000[0x8e0] = {};
    u8 enableBloom = 0;                  // +0x8e0: 1
    u8 reserved8e1[0x3f] = {};
    u8 enableLightShaft = 0;             // +0x920: 1
    u8 reserved921[0x1f] = {};
    u8 enableBloomDetect = 0;            // +0x940: 1
};
static_assert(NN_OFFSETOF(PostStageOptions, enableLightShaft) == 0x920);
static_assert(NN_OFFSETOF(PostStageOptions, enableBloomDetect) == 0x940);

/// The bloom's gate (the pipeline's object at +0x19e8, over the fields the gate reads)
struct BloomStage {
    static constexpr u32 Flag_NoDetect = 1u << 0;
    static constexpr u32 Flag_ForceDetect = 1u << 1;

    u8 reserved00[8] = {};
    const PostStageOptions* pOptions = nullptr;   // +0x08
    u8 reserved10[0x40] = {};
    u8 detectReady = 0;                  // +0x50: bit 0
    u8 reserved51[7] = {};
    u32 flags = 0;                       // +0x58: Flag_*
    u8 reserved5c[4] = {};
    Bloom* pBloom = nullptr;             // +0x60
    u8 reserved68[0x10] = {};
    const LightShaft* pLightShaft = nullptr;   // +0x78
    u8 reserved80[8] = {};
    const void* pDetect = nullptr;       // +0x88

    /// Draws the view's bloom, when it is on for it, over the light shaft's target when that is on too.
    void Draw(agl::JobHolder& holder, const BloomView& view, const PostTexture* pTexture);

private:
    const void* GetLightShaftTarget(u32 view) const;
    bool IsDetectUsed() const;
};
static_assert(NN_OFFSETOF(BloomStage, pBloom) == 0x60);
static_assert(NN_OFFSETOF(BloomStage, pDetect) == 0x88);

}  // namespace gsys
