#pragma once

#include "agl/agl_Draw.h"
#include "agl/agl_DrawContext.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_ParameterIO.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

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

/// What DrawTexture takes
struct TextureDrawArg {
    u32 type = 0;                        // +0x00: 1: another variation of the program
    u32 reserved04 = 0;
    u32 reserved08 = 0;
};
/// The texture over the whole target (full_texture_draw)
void DrawFullTexture(agl::DrawHolder& holder, agl::TextureSamplerData& texture, const TextureDrawArg& arg);
/// The corners of the screen (dof and bloom: no vertices but these)
void DrawScreenQuad(agl::DrawHolder& holder);

// ---- Depth of field ---------------------------------------------------------------------------------------------

/// A temporary texture of the first version's draw and the sampler on it
struct DofTexture {
    agl::DynamicTexture* pTexture = nullptr;   // +0x000
    ShadowTextureSampler sampler;           // +0x008
};
static_assert(sizeof(DofTexture) == 0x100);

struct DofViewParam {
    ShadowTextureSampler color;          // +0x000: the color target
    ShadowTextureSampler texture;        // +0x0f8: the depth texture the stage is given
    agl::RenderBuffer buffer;            // +0x1f0
    agl::RenderTargetColor target;       // +0x258
    u8 reserved338[0x28] = {};
    DofTexture blurMipmap;               // +0x360
    DofTexture blurWeight;               // +0x460
    DofTexture depthMipmap;              // +0x560
    ShadowTextureSampler final;          // +0x660
};
static_assert(NN_OFFSETOF(DofViewParam, buffer) == 0x1f0);
static_assert(NN_OFFSETOF(DofViewParam, target) == 0x258);
static_assert(NN_OFFSETOF(DofViewParam, blurMipmap) == 0x360);
static_assert(NN_OFFSETOF(DofViewParam, final) == 0x660);
static_assert(sizeof(DofViewParam) == 0x758);

/// One of a context's two vignetting shapes
struct DofVignettingShape {
    u8 reserved00[0x18] = {};
    s32 type = 0;                        // +0x18
    u8 reserved1c[0x1c] = {};
    nn::util::Float2 unk38{};            // +0x38
    u8 reserved40[0x18] = {};
    nn::util::Float2 unk58{};            // +0x58
    u8 reserved60[0x18] = {};
    nn::util::Float2 unk78{};            // +0x78
};
static_assert(sizeof(DofVignettingShape) == 0x80);

/// The lens whose blur the first version imitates
struct DofLens {
    f32 distance = 0.0f;                 // +0x0: in focus
    f32 fovy = 0.0f;                     // +0x4
    f32 fNumber = 0.0f;                  // +0x8
    f32 unitMeters = 0.0f;               // +0xc: the length of a unit
};

/// The first version's parameters (agl's depth of field). The names are the parameters' own.
struct DofContext {
    agl::utl::Parameter<u8> nearEnable;                 // +0x000
    agl::utl::Parameter<u8> farEnable;                  // +0x020
    agl::utl::Parameter<u8> depthBlur;                  // +0x040
    agl::utl::Parameter<u8> enableVignettingColor;      // +0x060
    agl::utl::Parameter<u8> enableVignettingBlur;       // +0x080
    agl::utl::Parameter<u8> enableVignetting2Shape;     // +0x0a0
    agl::utl::Parameter<u8> enableColorControl;         // +0x0c0
    agl::utl::Parameter<u8> enableColorReverse;         // +0x0e0
    agl::utl::Parameter<u8> indirectEnable;             // +0x100
    agl::utl::Parameter<u8> indirectDepthCancelEnable;  // +0x120
    agl::utl::Parameter<u8> enableReduceDraw;           // +0x140
    agl::utl::Parameter<u8> enableDofFarMax;            // +0x160
    agl::utl::Parameter<u8> enableIndirectFromFull;     // +0x180
    agl::utl::Parameter<f32> start;                     // +0x1a0
    agl::utl::Parameter<f32> end;                       // +0x1c0
    agl::utl::Parameter<f32> farStart;                  // +0x1e0: (the near blur's, by its label)
    agl::utl::Parameter<f32> farEnd;                    // +0x200
    agl::utl::Parameter<f32> level;                     // +0x220: the blur's level
    agl::utl::Parameter<f32> depthBlurAdd;              // +0x240
    agl::utl::Parameter<f32> dofFarMax;                 // +0x260
    agl::utl::Parameter<f32> saturateMin;               // +0x280
    agl::utl::Parameter<nn::util::Float4> colorCtrlDepth;     // +0x2a0
    agl::utl::Parameter<nn::util::Float2> indirectTexTrans;   // +0x2c8
    agl::utl::Parameter<nn::util::Float2> indirectTexScale;   // +0x2e8
    agl::utl::Parameter<f32> indirectTexRotate;         // +0x308
    agl::utl::Parameter<f32> indirectScale;             // +0x328
    agl::utl::Parameter<f32> vignettingBlur;            // +0x348
    agl::utl::Parameter<s32> vignettingBlend;           // +0x368
    agl::utl::Parameter<nn::util::Float4> vignettingColor;    // +0x388
    DofVignettingShape vignettingShapes[2];             // +0x3b0
    agl::utl::Parameter<nn::util::Float4> farMulColor;  // +0x4b0
    const agl::ShaderProgram* pMipmapProgram = nullptr;       // +0x4d8
    const agl::ShaderProgram* pFirstMipmapPrograms[2] = {};   // +0x4e0: by the draw's flagA
    const agl::ShaderProgram* pDepthMipmapProgram = nullptr;  // +0x4f0
    const agl::ShaderProgram* pFinalPrograms1[2] = {};        // +0x4f8: the stage's final type 1; by flagA
    const agl::ShaderProgram* pFinalPrograms[2] = {};         // +0x508
    const agl::ShaderProgram* pFinalIndirectPrograms[2] = {}; // +0x518
    const agl::ShaderProgram* pVignettingProgram = nullptr;   // +0x528
    const agl::ShaderProgram* pUpsampleProgram = nullptr;     // +0x530: the reduced draw's picture onto the target
    f32 scale = 0.0f;                                   // +0x538
    f32 scaleX = 0.0f;                                  // +0x53c
    f32 scaleY = 0.0f;                                  // +0x540
    u8 reserved544[4] = {};
    const void* pIndirectTexture = nullptr;             // +0x548
    nn::util::Float4 indirectUniform{};                 // +0x550: a pixel's size, the size's ratio, the scale
    f32 indirectTexMtx0[4] = {};
    f32 indirectTexMtx1[4] = {};
    u8 useBlurWeight = 0;                               // +0x580
    u8 reserved581[3] = {};
    u32 unk584 = 0;

    bool IsIndirectUsed() const { return indirectEnable.ref() == 1 && pIndirectTexture != nullptr && farEnable.ref() == 1; }
    /// The near and far ramps of a lens; false (nothing set) when it has no angle
    bool SetLens(const DofLens& lens);
    void SetIndirectScale(const nn::util::Float2& scale) { indirectTexScale.ref() = scale, UpdateIndirectMatrix(); }
    void SetIndirectTranslation(const nn::util::Float2& translation) { indirectTexTrans.ref() = translation, UpdateIndirectMatrix(); }
    void SetIndirectRotation(f32 rotation) { indirectTexRotate.ref() = rotation, UpdateIndirectMatrix(); }
    // Engine functions, not ported (f_8034c860: the programs for the parameters, f_80d02f30)
    void UpdatePrograms();
    void UpdateIndirectMatrix();

    /// Whether the indirect texture moves the picture as it is, not a smaller one
    bool IsIndirectFromFull() const;
    /// Whether the blur does something: a half of it is on, and it blurs or moves the picture
    bool IsBlurUsed() const;
    bool IsBlurWeightUsed() const { return useBlurWeight == 1 && !IsIndirectFromFull(); }
    bool IsDepthBlurUsed() const { return nearEnable.ref() == 1 && depthBlur.ref() == 1 && level.ref() > 0.0f; }
};
static_assert(NN_OFFSETOF(DofContext, start) == 0x1a0);
static_assert(NN_OFFSETOF(DofContext, level) == 0x220);
static_assert(NN_OFFSETOF(DofContext, colorCtrlDepth) == 0x2a0);
static_assert(NN_OFFSETOF(DofContext, vignettingBlend) == 0x368);
static_assert(NN_OFFSETOF(DofContext, vignettingShapes) == 0x3b0);
static_assert(NN_OFFSETOF(DofContext, pMipmapProgram) == 0x4d8);
static_assert(NN_OFFSETOF(DofContext, pVignettingProgram) == 0x528);
static_assert(NN_OFFSETOF(DofContext, pIndirectTexture) == 0x548);
static_assert(NN_OFFSETOF(DofContext, useBlurWeight) == 0x580);
static_assert(sizeof(DofContext) == 0x588);

/// What the first version's draw takes (filled by InitDraw)
struct DofDraw {
    u32 view = 0;                        // +0x00
    u32 pass = 1;                        // +0x04: Pass_*, what DrawMesh draws for it
    DofViewParam* pParam = nullptr;      // +0x08
    DofContext* pContext = nullptr;      // +0x10
    const agl::RenderBuffer* pBuffer = nullptr;   // +0x18
    f32 nearZ = 0.0f;                    // +0x20
    f32 farZ = 0.0f;                     // +0x24
    s32 width = 0;                       // +0x28: the color target's, 1 and up
    s32 height = 0;                      // +0x2c
    u8 flagA = 0;                        // +0x30: the stage's draw flags
    u8 flagB = 0;                        // +0x31
    u8 flagC = 0;                        // +0x32
    u8 reserved33[5] = {};

    static constexpr u32 Pass_FirstMipmap = 0;
    static constexpr u32 Pass_Mipmap = 1;
    static constexpr u32 Pass_DepthMipmap = 2;
    static constexpr u32 Pass_Final = 3;
    static constexpr u32 Pass_Vignetting = 4;
    static constexpr u32 Pass_Upsample = 5;
};
static_assert(NN_OFFSETOF(DofDraw, nearZ) == 0x20);
static_assert(NN_OFFSETOF(DofDraw, flagA) == 0x30);
static_assert(sizeof(DofDraw) == 0x38);

/// The numbers of the final picture's draw that come from the context and the planes
struct DofFinalUniform {
    f32 level[4] = {};      // the blur's level, 2 to its power, the far maximum, the saturation's
    f32 range[4] = {};      // the depth buffer's way back to distances, and the edges' depths
    f32 scale[4] = {};      // the weights of the far blur, the near blur and the two color ranges ...
    f32 offset[4] = {};     // ... are depth * scale + offset
    f32 depthMode[4] = {};  // where a program samples depths

    static DofFinalUniform Make(const DofDraw& draw);
    /// The depth buffer's way back to distances, and the edges' depths
    static void MakeRange(f32 (&out)[4], const DofDraw& draw);
    static void MakeDepthMode(f32 (&out)[4]);
    /// The near blur's range of depths: none of it at the far end, all of it at the near end
    static void MakeNearRange(f32 (&out)[4], const DofDraw& draw);
};

/// Two textures the passes of the other version ping-pong between
struct DofTexturePair {
    /// The texture the pass before wrote
    agl::DynamicTexture* GetOther() const { return textures[1 - current]; }
    /// The texture the next pass writes
    agl::DynamicTexture* GetCurrent() const { return textures[current]; }
    void Swap() { current = 1 - current; }

    agl::DynamicTexture* textures[2] = {};
    s32 current = 0;
};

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
    f32 reserved14[3] = {};
    f32 size[2] = {};                    // +0x20: the color target's (the map: its reciprocal)
    f32 firstZ = 0.0f;                   // +0x28
    f32 zRatio = 0.0f;                   // +0x2c
};
static_assert(sizeof(DofLensUniform) == 0x30);

/// The other version of the depth of field: circle of confusion maps, tile maxima, two blurs, the composite
struct DofOther {
    static constexpr u32 Quality_Custom = 3;

    void Draw(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& buffer, bool flipDepth, f32 nearZ, f32 farZ);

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
    void DrawCocMap(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& buffer, DofTexturePair& nearCoc,
                    DofTexturePair& farCoc, DofTexturePair& cocMap, f32 first, f32 second);
    void DrawTileReduce(agl::DrawHolder& holder, u32 view, agl::DynamicTexture* pTarget, agl::DynamicTexture* pSource);
    void DrawTileBlur(agl::DrawHolder& holder, u32 view, agl::DynamicTexture* pTarget, agl::DynamicTexture* pSource, f32 dx, f32 dy);
    void DrawTilePass(agl::DrawHolder& holder, u32 view, const agl::ShaderProgram& program, const agl::DynamicTexture& source,
                      f32 dx, f32 dy);
    void DrawBlur(agl::DrawHolder& holder, u32 view, DofTexturePair& nearCoc, DofTexturePair& farCoc, DofTexturePair& cocMap,
                  agl::DynamicTexture* pTiles, s32 size, bool fill);
    void DrawComposite(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& buffer, const DofTexturePair& nearCoc,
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
    static bool IsWanted();   // the player's setting
    /// Whether the first version blurs anything
    static bool IsFinalUsed(const DofContext& context);

    static constexpr s32 Type_Final = 0;
    static constexpr s32 Type_Other = 1;
    static constexpr s32 FinalType_1 = 1;       // other programs of the final picture
    static constexpr s32 FinalType_Level = 2;   // the target shows one mip level

    /// Draws the view's depth of field, when it is on for it
    void Draw(agl::DrawHolder& holder, u32 view, agl::RenderBuffer& buffer, const agl::TextureData& depth, bool flagA,
              bool flagB, bool flagC, f32 nearZ, f32 farZ);

    /// Draws the first version: the temporary textures, their mip levels, the blurred picture, the vignetting.
    void DrawFinal(agl::DrawHolder& holder, DofDraw& draw);

    u8 reserved0000[8] = {};
    u32 viewMask = 0;                    // +0x0008: bit v: on for view v
    u8 reserved000c[0xc] = {};
    u32 contextMask = 0;                 // +0x0018: view & it is the view's context
    u8 reserved001c[0x14] = {};
    DofContext context;                  // +0x0030: the stage's own parameters
    u32 viewParamCount = 0;              // +0x05b8: a view at or past it takes the first
    u8 reserved05bc[4] = {};
    DofViewParam* pViewParams = nullptr;   // +0x05c0
    u32 contextCount = 0;                // +0x05c8: a context at or past it takes the first
    u8 reserved05cc[4] = {};
    DofContext* const* ppContexts = nullptr;   // +0x05d0
    u8 reserved05d8[0x1e8] = {};
    s32 type = 0;                        // +0x07c0: Type_*; any other draws nothing
    u8 reserved07c4[0xc] = {};
    ShadowTextureSampler indirectTexture;   // +0x07d0
    s32 finalType = 0;                   // +0x08c8: FinalType_*
    f32 texelScale = 0.0f;               // +0x08cc: of the mip levels' sample offsets
    f32 sampleRadius = 0.0f;             // +0x08d0: of the final picture's sample offsets, in pixels
    f32 sampleAngle = 0.0f;              // +0x08d4: in degrees
    f32 unk8d8 = 0.0f;
    u8 reserved08dc[4] = {};
    /// A vignetting's shape: the part of the screen its color or blur covers
    struct Mesh {
        u8 reserved000[0x1a8] = {};
        agl::VertexArray vertices;       // +0x1a8
        agl::IndexStream indices;        // +0x388
    };
    static_assert(NN_OFFSETOF(Mesh, vertices) == 0x1a8);
    static_assert(NN_OFFSETOF(Mesh, indices) == 0x388);
    static_assert(sizeof(Mesh) == 0x3f0);
    static constexpr u32 MeshCount = 2;
    Mesh meshes[MeshCount];              // +0x08e0: by the vignetting's type
    u8 reserved10c0[0x20] = {};
    u8 enabled = 0;                      // +0x10e0: 1
    u8 reserved10e1[0x197] = {};
    DofOther other;                      // +0x1278

private:
    /// What the first version's draw takes, the view's samplers on the depth target and the texture
    static void InitDraw(DofDraw* pDraw, u32 view, DofViewParam& param, DofContext* pContext, agl::RenderBuffer& buffer,
                         const agl::TextureData& texture, bool flagA, bool flagB, bool flagC, f32 nearZ, f32 farZ);
    void AllocFinalTextures(agl::DrawHolder& holder, const DofDraw& draw, const DofContext& context);
    void FreeFinalTextures(u32 view);
    /// The depth's mip levels, when the near blur reads a blurred depth (dof_depth_mipmap)
    void DrawDepthMipmap(agl::DrawHolder& holder, DofDraw& draw);
    void SetTexelUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, const ShadowTextureSampler& sampler, u32 level) const;
    /// The picture's mip levels (dof_blur_mipmap), with a weight of each pixel when that is kept (dof_blur_mipmap_weight)
    void DrawBlurMipmap(agl::DrawHolder& holder, DofDraw& draw);
    /// What the pass covers: the screen, or a vignetting's shape (dof_mesh_draw)
    void DrawMesh(agl::DrawHolder& holder, const DofDraw& draw) const;
    static void BindVignetting(agl::DrawHolder& holder, const DofDraw& draw, const agl::ShaderProgram& program);
    static void DrawLevel(agl::DrawHolder& holder, const DofDraw& draw);
    void DrawFullMipmap(agl::DrawHolder& holder, DofViewParam& param);
    void BindFirstMipmap(agl::DrawHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw);
    /// The blurred picture onto the target, with the reduced draw first onto a level of the blur's texture
    void DrawBlur(agl::DrawHolder& holder, DofDraw& draw);
    void BeginReducedDraw(agl::DrawHolder& holder, const DofDraw& draw, const agl::DrawState& finalState);
    void EndReducedDraw(agl::DrawHolder& holder, const DofDraw& draw, const agl::DrawState& finalState);
    const agl::ShaderProgram& GetFinalProgram(const DofDraw& draw) const;
    void BindFinal(agl::DrawHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw);
    void BindIndirect(agl::DrawHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw);
    void DrawVignetting(agl::DrawHolder& holder, DofDraw& draw);
};
static_assert(NN_OFFSETOF(DofStage, viewMask) == 0x8);
static_assert(NN_OFFSETOF(DofStage, contextMask) == 0x18);
static_assert(NN_OFFSETOF(DofStage, context) == 0x30);
static_assert(NN_OFFSETOF(DofStage, indirectTexture) == 0x7d0);
static_assert(NN_OFFSETOF(DofStage, sampleAngle) == 0x8d4);
static_assert(NN_OFFSETOF(DofStage, viewParamCount) == 0x5b8);
static_assert(NN_OFFSETOF(DofStage, ppContexts) == 0x5d0);
static_assert(NN_OFFSETOF(DofStage, type) == 0x7c0);
static_assert(NN_OFFSETOF(DofStage, texelScale) == 0x8cc);
static_assert(NN_OFFSETOF(DofStage, enabled) == 0x10e0);
static_assert(NN_OFFSETOF(DofStage, other) == 0x1278);

// ---- Bloom --------------------------------------------------------------------------------------------------------

/// What the bloom's draws take (0x38 bytes)
struct BloomDrawArg {
    const agl::RenderBuffer* pBuffer = nullptr;   // +0x00
    const agl::Viewport* pViewport = nullptr;     // +0x08: the view's
    const agl::TextureData* pPicture = nullptr;   // +0x10: null: the buffer's color target
    const PostTexture* pTexture = nullptr;       // +0x18: the depth
    u8 isOtherFormat = 0;                // +0x20: 1 with a texture whose format is not one of 0x5a..0x5e
    u8 reserved21[7] = {};
    const void* pBufferInfo = nullptr;   // +0x28: the buffer's color target's texture
    const void* pAutoExposure = nullptr;      // +0x30: the auto exposure's sampler; null: the bloom is not scaled by it
};
static_assert(sizeof(BloomDrawArg) == 0x38);

/// The view the bloom is drawn for (engine layout over the fields read)
struct BloomView {
    u8 reserved000[8] = {};
    u8 index = 0;                        // +0x008
    u8 reserved009[0x517] = {};
    agl::RenderBuffer* pBuffer = nullptr;   // +0x520
    const agl::Viewport* pViewport = nullptr;     // +0x528
};
static_assert(NN_OFFSETOF(BloomView, pBuffer) == 0x520);
static_assert(NN_OFFSETOF(BloomView, pViewport) == 0x528);

/// How the bloom looks. What many of the numbers mean is a guess
struct BloomContext {
    static constexpr s32 Streak_Wide = 1;
    static constexpr s32 Streak_High = 2;

    u8 reserved000[0x18] = {};
    f32 start = 0.0f;   // where the first detection begins (+0x018)
    u8 reserved01c[0x1c] = {};
    f32 range = 0.0f;   // +0x038
    u8 reserved03c[0x1c] = {};
    f32 limit = 0.0f;   // +0x058
    u8 reserved05c[0x1c] = {};
    f32 color[4] = {};   // +0x078: its last component multiplies the others
    u8 reserved088[0x18] = {};
    f32 spread = 0.0f;   // +0x0a0: how far the levels' weights reach
    u8 reserved0a4[0x1c] = {};
    f32 start2 = 0.0f;   // the same for the second detection (+0x0c0)
    u8 reserved0c4[0x1c] = {};
    f32 range2 = 0.0f;   // +0x0e0
    u8 reserved0e4[0x1c] = {};
    f32 limit2 = 0.0f;   // +0x100
    u8 reserved104[0x1c] = {};
    f32 streakColor[4] = {};   // +0x120
    u8 reserved130[0x38] = {};
    u8 hasNear = 0;   // +0x168: 1: by the distance, between two of them
    u8 reserved169[0x1f] = {};
    f32 nearFrom = 0.0f;   // +0x188
    u8 reserved18c[0x1c] = {};
    f32 nearTo = 0.0f;   // +0x1a8
    u8 reserved1ac[0x1c] = {};
    f32 nearAmount = 0.0f;   // +0x1c8
    u8 reserved1cc[0x1c] = {};
    f32 nearValue = 0.0f;   // +0x1e8
    u8 reserved1ec[0x1c] = {};
    u8 hasFar = 0;   // +0x208
    u8 reserved209[0x1f] = {};
    f32 farFrom = 0.0f;   // +0x228
    u8 reserved22c[0x1c] = {};
    f32 farTo = 0.0f;   // +0x248
    u8 reserved24c[0x1c] = {};
    f32 farAmount = 0.0f;   // +0x268
    u8 reserved26c[0x3c] = {};
    u8 hasThird = 0;   // +0x2a8
    u8 reserved2a9[0x1f] = {};
    f32 thirdFrom = 0.0f;   // +0x2c8
    u8 reserved2cc[0x1c] = {};
    f32 thirdTo = 0.0f;   // +0x2e8
    u8 reserved2ec[0x1c] = {};
    f32 thirdValue = 0.0f;   // +0x308
    u8 reserved30c[0x1c] = {};
    f32 thirdAmount = 0.0f;   // +0x328
    u8 reserved32c[0x1c] = {};
    f32 levelColor0[4] = {};   // +0x348: the levels' own colors
    u8 reserved358[0x18] = {};
    f32 levelColor1[4] = {};   // +0x370
    u8 reserved380[0x18] = {};
    f32 levelColor2[4] = {};   // +0x398
    u8 reserved3a8[0x18] = {};
    f32 levelColor3[4] = {};   // +0x3c0
    u8 reserved3d0[0x38] = {};
    s32 isAdded = 0;   // +0x408: 1: the picture is added to
    u8 reserved40c[0x44] = {};
    s32 streak = 0;   // +0x450: Streak_*
    u8 reserved454[0x1c] = {};
    s32 streakCount = 0;   // +0x470
    u8 reserved474[0x1c] = {};
    u8 unk490 = 0;   // +0x490: the program's first option
    u8 reserved491[0xff] = {};
    u8 autoExposurePowerEnable = 0;  // +0x590: 1
    u8 reserved591[0x1f] = {};
    f32 autoExposurePower = 0.0f;  // +0x5b0
};

/// Bloom::sizeFlags
enum class BloomSizeFlag : u16 {
    None = 0,
    Reduce = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(BloomSizeFlag)

/// Bloom::flags
enum class BloomFlag : u16 {
    None = 0,
    NotDrawn = 1u << 0,
    NoDepth = 1u << 1,
    NotAdded = 1u << 2,
    NoBlur = 1u << 3,
    NotCombined = 1u << 4,
    NotLast = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(BloomFlag)

/// The bloom's object
struct Bloom {
    static constexpr u32 AllViews = 0xffffffff;
    static constexpr u32 LevelCount = 5;
    static constexpr s32 LevelMode_Own = 0;      // each level's own color
    static constexpr s32 LevelMode_Spread = 1;   // weights by the spread
    static constexpr BloomFlag Flags_Debug = static_cast<BloomFlag>(7u << 4);

    /// A chain of textures, each half the size of the one before
    struct Set {
        agl::DynamicTexture* levels[LevelCount] = {};
        ShadowTextureSampler sampler;    // +0x028
        agl::RenderTargetColor target;   // +0x120
        u8 reserved210[0x228 - 0x120 - sizeof(agl::RenderTargetColor)] = {};
    };
    static_assert(sizeof(Set) == 0x228);

    struct View {
        ShadowTextureSampler sampler;    // +0x000: shows the result
        agl::RenderBuffer buffer;        // +0x0f8
        Set sets[2];                     // +0x160: the bloom, the streaks
        const agl::TextureData* pExtra = nullptr;   // +0x5b0: the result is added to it
        f32 scale = 0.0f;                // +0x5b8
        f32 scale2 = 0.0f;               // +0x5bc
        u8 reserved5c0[0xc] = {};
        f32 exposure = 0.0f;             // +0x5cc
        f32 nearZ = 0.0f;                // +0x5d0
        f32 farZ = 0.0f;                 // +0x5d4

        void SetSize(u32 width, u32 height);
    };
    static_assert(sizeof(View) == 0x5d8);
    static_assert(NN_OFFSETOF(View, buffer) == 0xf8);
    static_assert(NN_OFFSETOF(View, sets) == 0x160);
    static_assert(NN_OFFSETOF(View, pExtra) == 0x5b0);
    static_assert(NN_OFFSETOF(View, exposure) == 0x5cc);

    /// (pass_bloom_detect) isKept: the result is not drawn and stays for others
    void DrawPass(agl::DrawHolder& holder, u32 view, const BloomDrawArg& arg, u32 isKept);

    u8 reserved000[0x8] = {};
    u32 viewMask = 0;   // +0x008: bit v: on for view v
    u8 reserved00c[0xc] = {};
    u32 contextMask = 0;   // +0x018
    u8 reserved01c[0x3fc] = {};
    s32 editType = 0;   // +0x418: edit_type: LevelMode_*
    u8 reserved41c[0xc4] = {};
    // +0x4e0: enable_luminance_offset (the names from here to composePower are the object's own)
    u8 enableLuminanceOffset = 0;
    u8 reserved4e1[0x1f] = {};
    u8 enableClampedLuminance = 0;  // +0x500: enable_clamped_luminance
    u8 reserved501[0x1f] = {};
    u8 enableOldCalc = 0;  // +0x520: enable_old_calc
    u8 reserved521[0x1f] = {};
    f32 luminanceIntensity = 0.0f;  // +0x540: luminance_intensity
    u8 reserved544[0x1c] = {};
    f32 clampedLuminance = 0.0f;  // +0x560: clamped_luminance
    u8 reserved564[0x1c] = {};
    u8 composePowerEnable = 0;  // +0x580: compose_power_enable: the last program's second option
    u8 reserved581[0x1f] = {};
    f32 composePower = 0.0f;  // +0x5a0: compose_power
    u8 reserved5a4[0x4c] = {};
    f32 weights[3] = {};   // +0x5f0: of red, green and blue
    u8 reserved5fc[0x4] = {};
    u32 viewCount = 0;   // +0x600: a view at or past it takes the first
    u8 reserved604[0x4] = {};
    View* pViews = nullptr;   // +0x608
    u32 contextCount = 0;   // +0x610: a context at or past it takes the first
    u8 reserved614[0x4] = {};
    const BloomContext* const* ppContexts = nullptr;   // +0x618
    u8 reserved620[0x1e8] = {};
    u8 enabled = 0;   // +0x808: 1
    u8 reserved809[0x7] = {};
    BloomFlag flags = BloomFlag::None;  // +0x810
    BloomSizeFlag sizeFlags = BloomSizeFlag::None;  // +0x812
    u32 format = 0;   // +0x814: of its textures

private:
    View& GetView(u32 view) const { return pViews[view < viewCount ? view : 0u]; }
    const BloomContext& GetContext(u32 view) const;
    void Detect(agl::DrawHolder& holder, u32 view, const BloomDrawArg& arg, u32 width, u32 height);
    const agl::ShaderProgram& GetDetectProgram(const BloomContext& context, const View& view, bool isOtherFormat) const;
    void SetDetectConstants(agl::DrawHolder& holder, const agl::ShaderProgram& program, const BloomContext& context, const View& view) const;
    void SetDepthConstants(agl::DrawHolder& holder, const agl::ShaderProgram& program, const BloomContext& context, const View& view,
                           const agl::TextureData& picture) const;
    /// The level halved to the next one and blurred there (pass_bloom_blur)
    void Blur(agl::DrawHolder& holder, View& view, u32 level) const;
    void Combine(agl::DrawHolder& holder, View& view, const BloomContext& context, const BloomDrawArg& arg) const;
    void DrawStreaks(agl::DrawHolder& holder, View& view, const BloomContext& context) const;
    void DrawStreakStep(agl::DrawHolder& holder, View& view, const BloomContext& context, f32 width, f32 height,
                        agl::DynamicTexture*& pStreak) const;
    void AddExtra(agl::DrawHolder& holder, View& view) const;
    void DrawResult(agl::DrawHolder& holder, View& view, const BloomContext& context, const BloomDrawArg& arg) const;
};
static_assert(NN_OFFSETOF(BloomContext, color) == 0x78);
static_assert(NN_OFFSETOF(BloomContext, streakColor) == 0x120);
static_assert(NN_OFFSETOF(BloomContext, hasNear) == 0x168);
static_assert(NN_OFFSETOF(BloomContext, hasFar) == 0x208);
static_assert(NN_OFFSETOF(BloomContext, hasThird) == 0x2a8);
static_assert(NN_OFFSETOF(BloomContext, levelColor0) == 0x348);
static_assert(NN_OFFSETOF(BloomContext, levelColor3) == 0x3c0);
static_assert(NN_OFFSETOF(BloomContext, isAdded) == 0x408);
static_assert(NN_OFFSETOF(BloomContext, unk490) == 0x490);
static_assert(NN_OFFSETOF(BloomContext, autoExposurePowerEnable) == 0x590);
static_assert(NN_OFFSETOF(BloomContext, autoExposurePower) == 0x5b0);
static_assert(NN_OFFSETOF(Bloom, contextMask) == 0x18);
static_assert(NN_OFFSETOF(Bloom, editType) == 0x418);
static_assert(NN_OFFSETOF(Bloom, enableOldCalc) == 0x520);
static_assert(NN_OFFSETOF(Bloom, weights) == 0x5f0);
static_assert(NN_OFFSETOF(Bloom, pViews) == 0x608);
static_assert(NN_OFFSETOF(Bloom, ppContexts) == 0x618);
static_assert(NN_OFFSETOF(Bloom, enabled) == 0x808);
static_assert(NN_OFFSETOF(Bloom, format) == 0x814);

/// The auto exposure (agl::pfx::AutoExposure)
struct AutoExposureContext {
    u8 reserved00[0x18] = {};
    u8 enabled = 0;                      // +0x18: 1
};
struct AutoExposureTarget {
    u8 reserved000[0x430] = {};
};
struct AutoExposureView {
    u8 reserved0000[0x12b4] = {};
    s32 current = 0;                     // +0x12b4: the current target
    u8 reserved12b8[0x138] = {};

    /// Target k begins at +0x430 * k; what the bloom takes lies 0x1f8 into it.
    const u8* GetCurrentTarget() const { return reinterpret_cast<const u8*>(this) + sizeof(AutoExposureTarget) * current + 0x1f8; }
};
struct AutoExposure {
    u8 reserved000[0x18] = {};
    u32 contextMask = 0;                 // +0x018
    u8 reserved01c[0x2c4] = {};
    u32 viewCount = 0;                   // +0x2e0: a view at or past it takes the first
    u8 reserved2e4[4] = {};
    const AutoExposureView* pViews = nullptr;  // +0x2e8
    u32 contextCount = 0;                // +0x2f0
    u8 reserved2f4[4] = {};
    const AutoExposureContext* const* ppContexts = nullptr;  // +0x2f8
};
static_assert(sizeof(AutoExposureView) == 0x13f0);
static_assert(NN_OFFSETOF(AutoExposureView, current) == 0x12b4);
static_assert(NN_OFFSETOF(AutoExposure, viewCount) == 0x2e0);
static_assert(NN_OFFSETOF(AutoExposure, ppContexts) == 0x2f8);

/// The render options (RenderOptions) as the bloom reads them
struct PostStageOptions {
    u8 reserved000[0x8e0] = {};
    u8 bloom = 0;   // +0x8e0: 1
    u8 reserved8e1[0x3f] = {};
    u8 autoExposure = 0;   // +0x920: 1
    u8 reserved921[0x1f] = {};
    u8 hdr = 0;   // +0x940: 1
};
static_assert(NN_OFFSETOF(PostStageOptions, autoExposure) == 0x920);
static_assert(NN_OFFSETOF(PostStageOptions, hdr) == 0x940);

/// BloomStage::flags
enum class BloomStageFlag : u32 {
    None = 0,
    NoHdr = 1u << 0,
    KeepsBloom = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(BloomStageFlag)

/// The bloom's gate (the pipeline's object at +0x19e8, over the fields the gate reads)
struct BloomStage {
    static bool IsWanted();   // the player's setting

    u8 reserved00[8] = {};
    const PostStageOptions* pOptions = nullptr;   // +0x08
    u8 reserved10[0x40] = {};
    u8 isHdrReady = 0;                            // +0x50: bit 0
    u8 reserved51[7] = {};
    BloomStageFlag flags = BloomStageFlag::None;  // +0x58
    u8 reserved5c[4] = {};
    Bloom* pBloom = nullptr;             // +0x60
    u8 reserved68[0x10] = {};
    const AutoExposure* pAutoExposure = nullptr;  // +0x78
    u8 reserved80[8] = {};
    const void* pHdr = nullptr;                   // +0x88

    /// Draws the view's bloom, when it is on for it, scaled by the auto exposure when that is on too.
    void Draw(agl::DrawHolder& holder, const BloomView& view, const PostTexture* pTexture);

private:
    const void* GetAutoExposureTarget(u32 view) const;
    bool IsTakenByHdr() const;
};
static_assert(NN_OFFSETOF(BloomStage, pBloom) == 0x60);
static_assert(NN_OFFSETOF(BloomStage, pHdr) == 0x88);

}  // namespace gsys
