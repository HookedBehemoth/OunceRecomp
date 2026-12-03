#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_DrawContext.h"
#include "gsys/gsys_ViewCameraHolder.h"
#include "gsys/gsys_EnvObject.h"
#include "gsys/gsys_Cull.h"
#include "gsys/gsys_Shadow.h"
#include <cfloat>
#include <cstring>

#include "nn/os/os_Mutex.h"
#include "agl/agl_RenderTarget.h"
#include "agl/agl_TextureSampling.h"
#include "agl/agl_ParameterIO.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Delegate1.h"
#include "sead/sead_Frustum.h"
#include "sead/sead_Projection.h"

// The sun shadow's engine objects: one SunShadow per view (the "F" of the shadow module's depth shadow set), its
// render target, its cascade records and the fit state of the light. Offsets are the engine's; spans nobody reads
// are reservedXXXX arrays. ShadowBody and its polygons (the record's body) are in gsys_Shadow.h.

namespace gsys {

struct RenderQueue;
struct RmViewRecord;

/// A C++ pointer to member function as the engine stores it (0x10 bytes): the code address, or the vtable offset
/// when `adjust` bit 0 is set; the object it runs on is the owner + (adjust >> 1).
struct ShadowMemberFunction {
    u64 function = 0;  // +0x00
    s64 adjust = 0;    // +0x08: this adjustment << 1 | virtual
};
static_assert(sizeof(ShadowMemberFunction) == 0x10);

/// The selector of the sun shadow's cull class functions (SunShadow::boundingCalcType).
enum class ShadowBoundingCalcType : s32 {
    Type0 = 0,       // the plane tests and a bounds accumulation
    Type1 = 1,       // the plane tests and the record's bounds (the alternate pair when hasLightFit is 1)
    PlanesOnly = 2,  // the plane tests only; the culler inlines them and skips its multi-part branch
};

/// ShadowCascadeRecord::matrixCalcType: how the cascade's light basis and fit are built.
namespace ShadowMatrixCalcType {
constexpr s32 Type0 = 0;
constexpr s32 Type1 = 1;
constexpr s32 Type2 = 2;   // the light basis from the second basis function; the type-2 box snap
constexpr u32 Count = 3;   // an index at or past it reads entry 0 of the type table (0, 1, 2)
}  // namespace ShadowMatrixCalcType

/// ShadowCascadeFitState::fitType and ShadowCascadeRecord::fitType (bit flags of one byte).
namespace ShadowFitFlag {
constexpr u8 Lit = 1u << 0;  // 1: the LiSPSM fit and the cull planes lit by the light; also read as bit 0 by the
                             // record fit (clear: the body is clipped by the inverse light projection)
}  // namespace ShadowFitFlag

/// The light's view and projection that every cascade record is fitted in (0x74 bytes, SunShadow::fitState).
struct ShadowCascadeFitState {
    nn::util::MatrixRowMajor4x3f lightView = {};  // +0x00: the light's view
    nn::util::MatrixRowMajor4x4f lightProj = {};  // +0x30: the light's projection
    u8 fitType = 0;                               // +0x70: ShadowFitFlag
    u8 reserved71[3] = {};                        // +0x71
};
static_assert(sizeof(ShadowCascadeFitState) == 0x74);
static_assert(NN_OFFSETOF(ShadowCascadeFitState, lightProj) == 0x30);
static_assert(NN_OFFSETOF(ShadowCascadeFitState, fitType) == 0x70);

struct ShadowCascadeRecord;

/// The record's class functions (pointers to member, 0x10 bytes as the engine stores them): a box or a sphere (centre,
/// radius) in the camera's space to its light-space box (min, max).
using ShadowBoxFunction = void (ShadowCascadeRecord::*)(ShadowBox* pOut, const ShadowBox& box) const;
using ShadowSphereFunction = void (ShadowCascadeRecord::*)(ShadowBox* pOut, const nn::util::Float4& sphere) const;
static_assert(sizeof(ShadowBoxFunction) == 0x10);

/// One shadow cascade (0x628 bytes, SunShadow::pRecords[k]): the fitted light matrices, the light-space boxes, the
/// frustum slice body and the cull planes.
struct ShadowCascadeRecord {
    u8 reserved00[0x38] = {};                       // +0x00
    ShadowSphereFunction sphereFunction = nullptr;  // +0x38: (centre, r) to the box (centre - r, centre + r), then boxFunction
    ShadowBoxFunction boxFunction = nullptr;        // +0x48: (min, max) in light space; the lit fit's or the plain one
    u8 reserved58[0x18] = {};                       // +0x58
    s32 matrixCalcType = 0;                         // +0x70: ShadowMatrixCalcType
    u8 reserved74[0xc] = {};                        // +0x74
    ShadowBody body = {};                           // +0x80: the frustum slice (0xb0 bytes)
    f32 samePointEpsilon = 0.0f;                    // +0x130: the body's point-equality and nearest-depth tolerance
    u8 reserved134[4] = {};                         // +0x134
    s32 cornerMin[3] = {};                          // +0x138: the NDC box corner (0..7) with the least x, y, z
    f32 nearDistance = 0.0f;                        // +0x144: the cascade's near split
    s32 cornerMax[3] = {};                          // +0x148: the corner with the greatest x, y, z
    f32 farDistance = 0.0f;                         // +0x154: the cascade's far split
    nn::util::MatrixRowMajor4x3f lightView = {};    // +0x158: the light basis' view
    nn::util::MatrixRowMajor4x4f lightProj = {};    // +0x188: the light basis' projection
    nn::util::MatrixRowMajor4x3f warpView = {};     // +0x1c8: LiSPSM: light-space LookAt toward the post-projection light direction
    nn::util::MatrixRowMajor4x4f warpProj = {};     // +0x1f8: LiSPSM: frustum projection times the near-plane translation
    nn::util::MatrixRowMajor4x3f planesView = {};   // +0x238: the fitted view (a copy of lightView, or the LiSPSM fit's)
    nn::util::MatrixRowMajor4x4f planesProj = {};   // +0x268: the fitted projection
    nn::util::MatrixRowMajor4x4f texMatrix = {};    // +0x2a8: shadow texture matrix: depth bias table * planesProj * planesView
    nn::util::MatrixRowMajor4x3f cameraView = {};   // +0x2e8: the camera's view the record was set up from
    nn::util::MatrixRowMajor4x4f cameraProj = {};   // +0x318: the camera's projection
    ShadowBox boxes[12] = {};                       // +0x358: [0..5] caster boxes in the camera's space (reset to
                                                    // (FLT_MAX, -FLT_MAX) on exit); [6..11] their light-space merges
    ShadowBox unionBox = {};                        // +0x478: union of boxes[6..11]
    ShadowCascadePlanes planes = {};                // +0x490: the cull planes (count, then up to 24 planes)
    u8 fitType = 0;                                 // +0x614: ShadowFitFlag
    u8 reserved615[3] = {};                         // +0x615
    nn::util::Float2 fitOffset = {};                // +0x618: the fitted box's offset in box units (0 unless the type-2 snap)
    nn::util::Float2 fitScale = {};                 // +0x620: 1, or the type-2 snap's extent ratio

    /// The class functions of a lit record (ShadowFitFlag::Lit): the box's extreme corners (cornerMin, cornerMax)
    /// through the light view.
    void CalcLitBox(ShadowBox* pOut, const ShadowBox& box) const;
    void CalcLitSphereBox(ShadowBox* pOut, const nn::util::Float4& sphere) const;
    /// The class functions of a plain record: the box through the light view and projection, clamped to -1..1.
    void CalcPlainBox(ShadowBox* pOut, const ShadowBox& box) const;
    void CalcPlainSphereBox(ShadowBox* pOut, const nn::util::Float4& sphere) const;

    /// Merges each non-empty caster box (boxes[k], k < 6) through boxFunction into boxes[6 + k], and boxes[6..11] into
    /// unionBox.
    void MergeCasterBoxes();
    /// Clips the body by the faces of the box with these corners (mask bit k: face k; the faces' order is the box
    /// corners' of BuildBoxCorners), each turned away from the box's centre.
    void ClipBodyByBoxFaces(const nn::util::Float3 corners[8], u32 faceMask);
    /// Clips the body by the faces of a box given in a space whose inverse is toWorld (an affine view, or a
    /// projection with the divide by w).
    void ClipBodyByBox(const ShadowBox& box, const nn::util::MatrixRowMajor4x3f& toWorld, u32 faceMask);
    void ClipBodyByBox(const ShadowBox& box, const nn::util::MatrixRowMajor4x4f& toWorld, u32 faceMask);
    /// Fits the cascade to its casters: their light-space boxes merged, the body clipped to their union (and, unlit,
    /// to the light basis' box), the light projection fitted to it (FitShadowCascade with the texel grid
    /// (gridWidth, gridHeight) and the near / far offsets), and the shadow texture matrix of the fit.
    void FitToCasters(s32 gridWidth, s32 gridHeight, f32 nearOffset, f32 farOffset);
};
static_assert(sizeof(ShadowCascadeRecord) == 0x628);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, sphereFunction) == 0x38);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, boxFunction) == 0x48);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, matrixCalcType) == 0x70);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, body) == 0x80);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, samePointEpsilon) == 0x130);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, cornerMin) == 0x138);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, nearDistance) == 0x144);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, cornerMax) == 0x148);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, farDistance) == 0x154);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, lightView) == 0x158);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, lightProj) == 0x188);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, warpView) == 0x1c8);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, warpProj) == 0x1f8);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, planesView) == 0x238);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, planesProj) == 0x268);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, texMatrix) == 0x2a8);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, cameraView) == 0x2e8);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, cameraProj) == 0x318);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, boxes) == 0x358);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, unionBox) == 0x478);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, planes) == 0x490);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, fitType) == 0x614);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, fitOffset) == 0x618);
static_assert(NN_OFFSETOF(ShadowCascadeRecord, fitScale) == 0x620);

/// The depth array texture of the cascades (SunShadowTarget::pDepthArray): the fields the passes read.
struct ShadowDepthArray {
    u8 reserved00[0x44] = {};  // +0x00
    u16 layerCount = 0;        // +0x44: layers
    u8 reserved46[4] = {};     // +0x46
    u16 textureType = 0;       // +0x4a: ShadowDepthTextureType
};
static_assert(NN_OFFSETOF(ShadowDepthArray, layerCount) == 0x44);
static_assert(NN_OFFSETOF(ShadowDepthArray, textureType) == 0x4a);

namespace ShadowDepthTextureType {
constexpr u16 Texture2D = 1;
constexpr u16 Texture2DArray = 4;  // the VSM pass uses its array variations
}  // namespace ShadowDepthTextureType

/// SunShadowTarget::flags750 (the engine's target flag byte).
namespace ShadowTargetFlag {
constexpr u8 Dirty = 1u << 0;            // or'ed from viewOverride by the VSM pass
constexpr u8 Reallocate = 1u << 1;       // reallocate the depth array before the next cascade; cleared after
constexpr u8 SliceByLayers = 1u << 2;    // layer = k % layersPerSlice, slice = k / layersPerSlice
}  // namespace ShadowTargetFlag

/// SunShadowTarget::dirty (what changed since the target was last set).
namespace ShadowTargetDirty {
constexpr u32 Slice = 1u << 0;
constexpr u32 Layer = 1u << 1;
}  // namespace ShadowTargetDirty

/// A render target on the pass holder's stack (opaque: its pop is the engine's virtual function).

/// The engine functions the cascade end calls (not ported): a target's pop off the holder's stack (its virtual
/// function) and the graphics system's flags word (bit 1: the cascade end's barrier also has bit 8).
void PopShadowRenderTarget(agl::RenderTarget* pTarget, agl::JobHolder* pHolder);
u32 GetGraphicsSystemFlags();

/// A viewport or scissor rectangle as the cascade setup hands it to the draw functions (sead::Viewport's fields; the
/// object's virtual table is the engine's, the draw functions' concern).
struct ShadowViewport {
    f32 minX = FLT_MAX, minY = FLT_MAX;     // the rectangle (left unset: empty)
    f32 maxX = -FLT_MAX, maxY = -FLT_MAX;
    s32 rotation = 0;                       // the device rotation
    f32 minZ = 0.0f, maxZ = 1.0f;
};

/// The cascade's scissor rectangle in a view of the given size: the record's offset and scale (its +0x618 / +0x620
/// pairs) scaled to the view, widened by the margin on each side, floored / ceiled to pixels and clamped to the view.
ShadowViewport CalcCascadeScissor(f32 viewWidth, f32 viewHeight, f32 margin, const nn::util::Float2& offset,
                                  const nn::util::Float2& scale);

/// The engine's draw state functions the cascade setup calls (not ported): the device rotation, the viewport and
/// scissor, the render target's setup with its clear (depth and stencil flags, the 33 clear values), and the free of
/// a target's block.
s32 GetDeviceRotation();
void SetShadowViewport(const ShadowViewport& viewport, agl::JobHolder* pHolder, void* pPassTarget);
void SetShadowScissor(const ShadowViewport& scissor, agl::JobHolder* pHolder, void* pPassTarget);
void SetupShadowRenderTarget(void* pPassTarget, agl::JobHolder* pHolder, const ShadowViewport& viewport,
                             u32 clearDepth, u32 clearStencil, const f32 clearValues[33]);
void FreeShadowBlock(void* pBlock);
void ShadowBarrier(agl::JobHolder* pHolder, u32 bits);

/// A uniform slot of a shader program (0x10 bytes): its location (-1: the program does not use it).
struct ShadowShaderUniform {
    s32 location = -1;          // +0x00
    u8 reserved04[0xc] = {};    // +0x04
};
static_assert(sizeof(ShadowShaderUniform) == 0x10);

/// A shader program of the graphics system (0x170 bytes; the fields the VSM pass reads).
struct ShadowShaderProgram {
    u8 reserved00[0x14] = {};                     // +0x00
    u32 setupPending = 0;                         // +0x14: != 0: the program's lazy setup runs (and clears it)
    u8 reserved18[0x20] = {};                     // +0x18
    u32 uniformCount = 0;                         // +0x38
    u8 reserved3C[4] = {};                        // +0x3c
    const ShadowShaderUniform* pUniforms = nullptr;   // +0x40
    u8 reserved48[0x128] = {};                    // +0x48
};
static_assert(sizeof(ShadowShaderProgram) == 0x170);
static_assert(NN_OFFSETOF(ShadowShaderProgram, setupPending) == 0x14);
static_assert(NN_OFFSETOF(ShadowShaderProgram, uniformCount) == 0x38);
static_assert(NN_OFFSETOF(ShadowShaderProgram, pUniforms) == 0x40);

/// A shader program's variations (options PASS x SAMPLER_2D_ARRAY for the VSM program): variation 0, then the others.
struct ShadowShaderVariations {
    u8 reserved00[0x10] = {};                     // +0x00
    ShadowShaderProgram* pBase = nullptr;         // +0x10: variation 0
    u32 count = 0;                                // +0x18: entries of pOthers
    u8 reserved1C[4] = {};                        // +0x1c
    ShadowShaderProgram* pOthers = nullptr;       // +0x20: variations 1.. (an index at or past count: entry 0)
};
static_assert(NN_OFFSETOF(ShadowShaderVariations, pBase) == 0x10);
static_assert(NN_OFFSETOF(ShadowShaderVariations, count) == 0x18);
static_assert(NN_OFFSETOF(ShadowShaderVariations, pOthers) == 0x20);

/// A texture's description as the shadow targets are allocated with (0x38 bytes).
struct ShadowTextureDesc {
    const char* pName = nullptr;   // +0x00
    u32 format = 0;                // +0x08: the graphics system's format (0x27: RG32F)
    u32 textureType = 1;           // +0x0c: ShadowDepthTextureType
    s32 width = 0;                 // +0x10
    s32 height = 0;                // +0x14
    s32 layerCount = 1;            // +0x18
    u32 mipCount = 1;              // +0x1c
    u64 word20 = 0;                // +0x20
    u32 word28 = 0;                // +0x28
    u32 word2C = 0;                // +0x2c
    u32 flags = 0;                 // +0x30
};
static_assert(sizeof(ShadowTextureDesc) == 0x38);
static_assert(NN_OFFSETOF(ShadowTextureDesc, layerCount) == 0x18);
static_assert(NN_OFFSETOF(ShadowTextureDesc, flags) == 0x30);

/// A render target's size words as the VSM pass hands them on (the framebuffer object's).
struct ShadowFramebufferSize {
    f32 width = 0.0f, height = 0.0f;
    f32 minX = 0.0f, minY = 0.0f;
    f32 maxX = 0.0f, maxY = 0.0f;
};

/// The color target view the VSM pass draws into (the fields it sets; kept across its passes and layers).
struct ShadowColorTargetView {
    const void* pTexture = nullptr;  // the texture the view copies in
    u32 dirty = 0xff;                // or'ed: 4 on each copy, ShadowTargetDirty on a layer or slice change
    u16 layer = 0;
    u8 slice = 0;
};

/// A texture as a sampler of a shader program reads it: the texture and its view bytes (layer and slice mode).
struct ShadowSamplerTexture {
    const void* pTexture = nullptr;
    u8 viewBytes[3] = {};
};

/// The engine's draw functions the VSM pass calls (not ported): the VSM program's variations (re-read per pass),
/// the layer count of a depth array, the textures' allocation and free and their views, the draw state, the
/// viewport, the fullscreen quad, the program's bind, lazy setup, uniforms, commit and texture, the color target's
/// begin and end, and the texture barrier after each pass.
ShadowShaderVariations& GetVsmShaderVariations();
s32 GetShadowTextureLayerCount(const ShadowDepthArray& texture);
void AllocateShadowTexture(void** ppTexture, agl::JobHolder* pHolder, u8 keep, const ShadowTextureDesc& desc);
void CreateShadowTextureView(void* pView, void* pTexture);
void* AllocateShadowTemporary(agl::JobHolder* pHolder, const ShadowTextureDesc& desc, u32 mode);
void FreeShadowTemporary(void* pTexture);
void SetVsmDrawState(agl::JobHolder* pHolder);
void SetShadowViewportScissor(const ShadowViewport& viewport, agl::JobHolder* pHolder,
                              const ShadowFramebufferSize& framebuffer);
void BindFullscreenQuad(agl::JobHolder* pHolder);
void BindShaderProgram(ShadowShaderProgram& program, agl::JobHolder* pHolder);
void SetupShaderProgram(ShadowShaderProgram& program);
void SetShaderUniform(const ShadowShaderUniform& uniform, agl::JobHolder* pHolder, u32 count, const f32* pValues);
void CommitShaderProgram(ShadowShaderProgram& program, agl::JobHolder* pHolder);
void BindShaderTexture(ShadowShaderProgram& program, agl::JobHolder* pHolder, u32 sampler,
                       const ShadowSamplerTexture& texture);
void BeginShadowColorTarget(ShadowColorTargetView& view, agl::JobHolder* pHolder,
                            const ShadowFramebufferSize& framebuffer, const ShadowViewport& viewport);
void DrawFullscreenQuad(agl::JobHolder* pHolder);
void EndShadowColorTarget(const ShadowFramebufferSize& framebuffer, agl::JobHolder* pHolder);
void ShadowTextureBarrier(const void* pTexture, agl::JobHolder* pHolder, u64 bits);

/// The sun shadow's render target (embedded in SunShadow at +0x398; the member offsets here are target offsets, the
/// A texture's size and kind, and the memory it needs
struct ShadowTextureInfo {
    u16 width = 0;             // +0x00
    u16 height = 0;            // +0x02
    u16 depth = 0;             // +0x04: the depth of a volume, the layers of an array
    u16 unk06 = 0;
    u8 unk08 = 0;
    u8 mipCount = 0;           // +0x09
    u16 dimension = 0;         // +0x0a: ShadowTextureDimension
    u32 unk0C = 0;
    u64 memorySize = 0;        // +0x10
    s32 memoryAlignment = 0;   // +0x18
    u32 mipMemorySize = 0;     // +0x1c: a texture with mip levels: added to the memory
    u8 unk20[8] = {};
};
static_assert(sizeof(ShadowTextureInfo) == 0x28);
static_assert(NN_OFFSETOF(ShadowTextureInfo, mipCount) == 0x09);
static_assert(NN_OFFSETOF(ShadowTextureInfo, memorySize) == 0x10);

/// A texture view's descriptor info as the shadow target holds it (ShadowTextureSampler::view; its words' meaning is
/// the graphics system's). Copied field by field: the padding words stay.
struct ShadowDepthViewInfo {
    u64 word00 = 0;            // +0x00
    u32 word08 = 0;            // +0x08
    u8 reserved0C[4] = {};     // +0x0c
    u64 word10 = 0;            // +0x10
    u64 word18 = 0;            // +0x18
    u64 word20 = 0;            // +0x20
    u32 word28 = 0;            // +0x28
    u8 reserved2C[4] = {};     // +0x2c
    u64 word30 = 0;            // +0x30
    u64 word38 = 0;            // +0x38
    ShadowTextureInfo info;    // +0x40
};
static_assert(sizeof(ShadowDepthViewInfo) == 0x68);
static_assert(NN_OFFSETOF(ShadowDepthViewInfo, word28) == 0x28);
static_assert(NN_OFFSETOF(ShadowDepthViewInfo, info) == 0x40);

/// The descriptor words a texture view is registered with (ShadowTextureSampler::viewDescriptor; the texture view
/// manager's).
struct ShadowViewDescriptor {
    u64 word00 = 0;            // +0x00
    u32 word08 = 0;            // +0x08
    u8 reserved0C[4] = {};     // +0x0c
    u64 word10 = 0;            // +0x10
    u64 word18 = 0;            // +0x18
};
static_assert(sizeof(ShadowViewDescriptor) == 0x20);

/// A texture's data as a sampler takes it (agl's, 0xc0 bytes: the projection shadows have an array of them; not a
/// ShadowTextureSampler, whose first 0xbb bytes have the same fields).
struct ShadowViewSource {
    ShadowDepthViewInfo depthView;             // +0x00
    s32 viewId = -1;                           // +0x68: the texture view manager's id (-1: none)
    u8 reserved6C[4] = {};                     // +0x6c
    ShadowViewDescriptor viewDescriptor;       // +0x70
    u8 viewExtra[0x28] = {};                   // +0x90
    u16 viewFlags = 0;                         // +0xb8
    u8 viewFlagsBA = 0;                        // +0xba
};
static_assert(sizeof(ShadowViewSource) == 0xc0);
static_assert(NN_OFFSETOF(ShadowViewSource, viewId) == 0x68);
static_assert(NN_OFFSETOF(ShadowViewSource, viewDescriptor) == 0x70);
static_assert(NN_OFFSETOF(ShadowViewSource, viewExtra) == 0x90);
static_assert(NN_OFFSETOF(ShadowViewSource, viewFlags) == 0xb8);
static_assert(NN_OFFSETOF(ShadowViewSource, viewFlagsBA) == 0xba);

/// A texture object of the texture view manager
struct TextureViewObject {
    u8 nvnTexture[0x80] = {};                  // +0x00: the NVNtexture
    s32 refCount = 0;                          // +0x80
    u16 counterIndex = 0;                      // +0x84
};
static_assert(NN_OFFSETOF(TextureViewObject, refCount) == 0x80);
static_assert(NN_OFFSETOF(TextureViewObject, counterIndex) == 0x84);

/// A view's reference of its texture object
struct TextureViewHandle {
    TextureViewObject* pTexture = nullptr;
};

/// A slot of the texture view manager: the view's reference count.
struct TextureViewSlot {
    static constexpr u32 Flag_Counted = 1u << 0;

    s32 refCount = 0;                          // +0x00
    u32 flags = 0;                             // +0x04
    u8 reserved08[0x10] = {};                  // +0x08
    TextureViewHandle* pHandle = nullptr;      // +0x18
    u8 reserved20[8] = {};                     // +0x20
};
static_assert(NN_OFFSETOF(TextureViewSlot, pHandle) == 0x18);
static_assert(sizeof(TextureViewSlot) == 0x28);

/// The words the GPU counts a texture's uses in
struct TextureViewCounter {
    u64 unk00 = 0;
    u64 unk08 = 0;
    u8 reserved10[0x10] = {};
};
static_assert(sizeof(TextureViewCounter) == 0x20);

/// An NVNtextureBuilder
struct TextureViewBuilder {
    u8 storage[0x80];
};

/// A free list of the texture view manager: the released slots.
struct TextureViewFreeList {
    s32 count = 0;                             // +0x00
    s32 capacity = 0;                          // +0x04
    TextureViewSlot** ppItems = nullptr;       // +0x08
};
static_assert(sizeof(TextureViewFreeList) == 0x10);

/// A list of unused objects
template <typename T>
struct TextureViewObjectList {
    s32 count = 0;                             // +0x00
    s32 capacity = 0;                          // +0x04
    T** ppItems = nullptr;                     // +0x08

    /// (dropped when the list is full)
    void Add(T* pItem) {
        if (count < capacity) ppItems[count++] = pItem;
    }
};

/// The graphics system's texture view manager (engine layout over the fields the shadow target uses): views by id,
/// reference counted; a view is registered on its first reference and its slot freed on its last release.
struct TextureViewManager {
    u8 reserved000[0x9d0] = {};                // +0x000
    nn::os::MutexType mutex;                   // +0x9d0: guards the free lists
    u32 slotCount = 0;                         // +0x9f0
    u8 reserved9F4[4] = {};                    // +0x9f4
    TextureViewSlot* pSlots = nullptr;         // +0x9f8
    TextureViewFreeList freeLists[2];          // +0xa00
    u8 reservedA20[0x10] = {};                 // +0xa20
    TextureViewObjectList<TextureViewHandle> handles;    // +0xa30
    u8 reservedA40[0x10] = {};                 // +0xa40
    TextureViewObjectList<TextureViewObject> textures;   // +0xa50
    u8 freeListIndex = 0;                      // +0xa60: 2 and up: list 0
    u8 reservedA61 = 0;                        // +0xa61
    u16 idBase = 0;                            // +0xa62: the id of slot 0
    u8 reservedA64[4] = {};                    // +0xa64
    s32 liveCount = 0;                         // +0xa68: the slots in use
    u8 reservedA6C[0x234] = {};                // +0xa6c
    agl::GPUMemBlockBase counters;             // +0xca0: TextureViewCounter

    /// The slot of a view id (an id past the slots: slot 0).
    TextureViewSlot& GetSlot(s32 id) const;
    /// Takes a reference of view `id`; on its first, the slot is cleared and the view registered (its new id).
    s32 ReferenceView(s32 id, const ShadowViewDescriptor& descriptor, const void* pExtra);
    /// Releases a reference of view `id`; on its last, the slot goes onto the current free list (when it has room).
    void ReleaseView(s32 id);
    /// Makes a texture object over the view's memory and registers it (desc_register_view): its id, -1: none
    s32 RegisterView(const ShadowViewDescriptor& descriptor, const void* pExtra, const void* pArg, const char* pName,
                     u32 flags);

private:
    void ReleaseHandle(TextureViewHandle& handle);
    void ResetCounter(const TextureViewObject& texture);
    /// An unused handle with a texture object: the view id's, a new one for -1; null: none (desc_texture_slot_b, not
    /// ported)
    TextureViewHandle* TakeHandle(const s32& id);
    /// Registers a texture object: its id, -1: no room (desc_register_texture, not ported)
    s32 RegisterTexture(TextureViewObject* pTexture, const void* pArg, const char* pName, u32 flags);
};
static_assert(NN_OFFSETOF(TextureViewManager, handles) == 0xa30);
static_assert(NN_OFFSETOF(TextureViewManager, textures) == 0xa50);
static_assert(NN_OFFSETOF(TextureViewManager, counters) == 0xca0);
static_assert(NN_OFFSETOF(TextureViewManager, mutex) == 0x9d0);
static_assert(NN_OFFSETOF(TextureViewManager, slotCount) == 0x9f0);
static_assert(NN_OFFSETOF(TextureViewManager, pSlots) == 0x9f8);
static_assert(NN_OFFSETOF(TextureViewManager, freeLists) == 0xa00);
static_assert(NN_OFFSETOF(TextureViewManager, freeListIndex) == 0xa60);
static_assert(NN_OFFSETOF(TextureViewManager, idBase) == 0xa62);
static_assert(NN_OFFSETOF(TextureViewManager, liveCount) == 0xa68);

/// The NVN calls of a texture object, and the description a builder takes from a texture's data (not ported)
void SetUpTextureBuilder(const void* pTextureData, TextureViewBuilder* pBuilder);
void SetTextureBuilderStorage(TextureViewBuilder* pBuilder, const void* pMemoryPool, u64 offset);
u64 GetTextureBuilderStorageSize(const TextureViewBuilder* pBuilder);
void InitializeTexture(TextureViewObject* pTexture, const TextureViewBuilder* pBuilder);
void FinalizeTexture(TextureViewObject* pTexture);
/// The number of texture objects that exist (the graphics system's)
s32& GetTextureCount();

/// The engine's: a sampler's id by its state (sampler_desc_register), the release of an id, and a new registration of a
/// sampler's texture, through a view with the swizzle or (null) as it is (desc_reregister)
struct ShadowTextureSampler;
s32 RegisterSampler(TextureViewManager& manager, const ShadowTextureSampler& sampler);
void ReleaseSampler(s16& samplerId);
void RegisterSamplerTexture(ShadowTextureSampler& sampler, const u8* pSwizzle);

/// The graphics system's texture view manager, view source and default depth view (engine globals, not ported).
TextureViewManager& GetTextureViewManager();
const ShadowViewSource& GetShadowViewSource();
/// The source of SyncSampledView (the graphics system's texture after GetShadowViewSource's).
const ShadowViewSource& GetSampledViewSource();
const void* GetDefaultShadowView();
/// Refreshes a depth view's descriptor info from a default view (engine function, not ported).
void RefreshDepthView(ShadowDepthViewInfo* pView, const void* pDefaultView);

/// A texture sampler of the shadow objects (agl's, 0xf8 bytes): the texture's view, its registration with the texture
/// view manager and the sampling state.
struct ShadowTextureSampler {
    ShadowTextureSampler() = default;

    ShadowDepthViewInfo view;                  // +0x00: the texture's view (descriptor words)
    s32 viewId = -1;                           // +0x68: the texture manager's view id (-1: none)
    u8 reserved6C[4] = {};                     // +0x6c
    ShadowViewDescriptor viewDescriptor;       // +0x70: the descriptor words registered for the view
    u8 viewExtra[0x28] = {};                   // +0x90: the registered view's copied block
    u16 viewFlags = 0;                         // +0xb8: copied from the source
    u8 viewFlagsBA = 0;                        // +0xba: copied from the source
    u8 reservedBB[0x11] = {};                  // +0xbb
    f32 unkCC = 0.0f;                          // +0xcc
    f32 minLod = 0.0f;                         // +0xd0
    f32 maxLod = 0.0f;                         // +0xd4
    f32 lodBias = 0.0f;                        // +0xd8
    u8 minFilter = 0;                          // +0xdc: ShadowSamplerFilter
    u8 magFilter = 0;                          // +0xdd
    u8 mipFilter = 0;                          // +0xde
    u8 wrapU = 0;                              // +0xdf: ShadowSamplerWrap
    u8 wrapV = 0;                              // +0xe0
    u8 wrapW = 0;                              // +0xe1
    u8 reservedE2[6] = {};                     // +0xe2
    u8 swizzle[4] = {};                        // +0xe8: ShadowTextureChannel: what the red, green, blue, alpha read
    u32 dirty = 0;                             // +0xec: Dirty_*: the sampler's object is made again
    u8 flags = 0;                              // +0xf0: Flag_*
    u8 reservedF1 = 0;                         // +0xf1
    s16 samplerId = 0;                         // +0xf2: the registered sampler's id (-1: none)
    u8 reservedF4[4] = {};                     // +0xf4

    static constexpr u32 Dirty_Texture = 1u << 0;
    static constexpr u32 Dirty_Wrap = 1u << 1;
    static constexpr u32 Dirty_Filter = 1u << 2;
    static constexpr u32 Dirty_Lod = 1u << 3;
    static constexpr u8 Flag_Swizzle = 1u << 1;
    static constexpr u8 Flag_SwizzleRegistered = 1u << 5;   // the registered view has the swizzle

    /// Makes every channel read one channel of the texture (None: each its own; another value changes nothing).
    void SetSwizzle(s32 source);

    /// Samples the source's texture: its view copied, the old registered view released and the source's taken.
    void ApplyTextureData(const ShadowViewSource& source);
    /// The same, but the sampler is not marked
    void ApplyView(const ShadowViewSource& source);
    /// The same of a texture data (which starts as a view source)
    void ApplyTextureData(const agl::TextureData& data) {
        ApplyTextureData(reinterpret_cast<const ShadowViewSource&>(data));
    }
    /// Registers the sampler and the texture's view again when something is dirty; false: nothing done here
    /// (gsys_TextureSamplerUpdate.cpp)
    bool Update();
    /// The engine's constructor (not ported; the members' initializers here are not its state)
    void Construct();
    void SetWrap(u8 wrap) {
        wrapU = wrap;
        wrapV = wrap;
        wrapW = wrap;
        dirty |= Dirty_Wrap;
    }
    void SetLod(f32 min, f32 max, f32 bias) {
        minLod = min;
        maxLod = max;
        lodBias = bias;
        dirty |= Dirty_Lod;
    }
    void SetFilter(u8 min, u8 mag, u8 mip) {
        minFilter = min;
        magFilter = mag;
        mipFilter = mip;
        dirty |= Dirty_Filter;
    }
};
static_assert(sizeof(ShadowTextureSampler) == 0xf8);
static_assert(NN_OFFSETOF(ShadowTextureSampler, minLod) == 0xd0);
static_assert(NN_OFFSETOF(ShadowTextureSampler, maxLod) == 0xd4);
static_assert(NN_OFFSETOF(ShadowTextureSampler, swizzle) == 0xe8);
static_assert(NN_OFFSETOF(ShadowTextureSampler, flags) == 0xf0);
static_assert(NN_OFFSETOF(ShadowTextureSampler, samplerId) == 0xf2);
static_assert(NN_OFFSETOF(ShadowTextureSampler, viewId) == 0x68);
static_assert(NN_OFFSETOF(ShadowTextureSampler, viewDescriptor) == 0x70);
static_assert(NN_OFFSETOF(ShadowTextureSampler, viewExtra) == 0x90);
static_assert(NN_OFFSETOF(ShadowTextureSampler, viewFlags) == 0xb8);
static_assert(NN_OFFSETOF(ShadowTextureSampler, minFilter) == 0xdc);
static_assert(NN_OFFSETOF(ShadowTextureSampler, wrapU) == 0xdf);
static_assert(NN_OFFSETOF(ShadowTextureSampler, dirty) == 0xec);

/// The values the shadow objects set; what they select in the sampler is the graphics system's.
/// The channel a sampler's swizzle reads
namespace ShadowTextureChannel {
constexpr u8 Red = 2;
constexpr u8 Green = 3;
constexpr u8 Blue = 4;
constexpr u8 Alpha = 5;
}  // namespace ShadowTextureChannel
namespace ShadowTextureDimension {
constexpr u32 Volume = 2;
constexpr u32 Array2d = 3;
}  // namespace ShadowTextureDimension
namespace ShadowSamplerFilter {
constexpr u8 None = 0;          // (mip levels) not filtered
constexpr u8 Value1 = 1;
constexpr u8 MipLinear = 2;     // the noise with mip levels
}
namespace ShadowSamplerWrap {
constexpr u8 Repeat = 1;       // "repeat" on
constexpr u8 NoRepeat = 7;     // "repeat" off
}  // namespace ShadowSamplerWrap

/// SunShadow offset is +0x398 more). Only the part up to layersPerSlice is known.
struct SunShadowTarget {
    u8 reserved00[0x50] = {};                  // +0x00
    u32 finishMode = 0;                        // +0x50: 1: the VSM pass runs after the cascades
    u8 reserved54[0x1c] = {};                  // +0x54
    s32 mapWidth = 0;                          // +0x70: the shadow map width (set per frame by the split update)
    u8 reserved74[0x1c] = {};                  // +0x74
    s32 mapHeight = 0;                         // +0x90
    u8 reserved94[0x1c] = {};                  // +0x94
    u32 reduceFilter = 0;                      // +0xb0: what makes the half size textures (ReduceDraw::Filter_*)
    u8 reservedB4[0x1c] = {};                  // +0xb4
    u8 viewDescriptorSync = 0;                 // +0xd0: bit 0 clear with one cascade: only the default view is refreshed;
                                               // also set from the config's byte per frame
    u8 reservedD1[0x1f] = {};                  // +0xd1
    u8 keyVariant = 0;                         // +0xf0: != 0: the cascade pass key's byte b8 is 0x5a, else 0x5c
    u8 reservedF1[0x1f] = {};                  // +0xf1
    u8 viewOverride = 0;                       // +0x110: set by the view update's override path; the VSM pass takes its
                                               // inverse as the temporary's allocation mode
    u8 reserved111[0x1f] = {};                 // +0x111
    u8 scissorEnabled = 0;                     // +0x130: 1: the record's scissor rectangle is set
    u8 reserved131[0x1f] = {};                 // +0x131
    u8 secondTextureBound = 0;                 // +0x150: bit 0: the second texture is bound
    u8 reserved151[0x1f] = {};                 // +0x151
    s32 cascadeCountCopy = 0;                  // +0x170: the cascade count n written by the split update
    u8 reserved174[0x1c] = {};                 // +0x174
    u8 thirdTextureBound = 0;                  // +0x190: the third texture
    u8 reserved191[0x1f] = {};                 // +0x191
    s32 cascadeCountThird = 0;                 // +0x1b0: with the third texture
    u8 reserved1B4[0x1c] = {};                 // +0x1b4
    f32 scissorMargin = 0.0f;                  // +0x1d0: widens the scissor rectangle on each side
    u8 reserved1D4[4] = {};                    // +0x1d4
    void* pSampledView = nullptr;              // +0x1d8: the shadow's sampled texture (depth view, or the VSM view)
    const ShadowDepthArray* pDepthArray = nullptr;  // +0x1e0: the cascades' depth array ("shadow_map_depth")
    ShadowTextureSampler depthView;            // +0x1e8: the depth array's sampler
    void* pVsmTarget = nullptr;                // +0x2e0: the "vsm" target
    u8 vsmView[0xf8] = {};                     // +0x2e8: its texture view (filled by the view creation)
    void* pDepthBlock = nullptr;               // +0x3e0: freed and cleared on reallocation
    u8 secondTexture[0xf8] = {};               // +0x3e8: the second texture (bound when secondTextureBound bit 0)
    void* pBlock4E0 = nullptr;                 // +0x4e0: likewise
    u8 thirdTexture[0xf8] = {};                // +0x4e8: the third texture
    u8 reserved5E0[8] = {};                    // +0x5e0: sub-object whose address is stored at pBindAddress
    u8 depthArrayQuery[0x10] = {};             // +0x5e8: object the needed-layer-count query takes
    u64 barrierWord = 0;                       // +0x5f8: != 0: the cascade end issues a barrier
    u8 reserved600[0x2c] = {};                 // +0x600
    u16 minLayers = 0;                         // +0x62c: the reallocation's layer count is at least this
    u8 reserved62E[3] = {};                    // +0x62e
    u8 allocArg = 0;                           // +0x631: passed to the allocation on reallocation
    u8 reserved632[0x86] = {};                 // +0x632
    u32 dirty = 0;                             // +0x6b8: ShadowTargetDirty
    u16 layer = 0;                             // +0x6bc: the current layer
    u8 slice = 0;                              // +0x6be: the current slice (cascade / layersPerSlice)
    u8 reserved6BF = 0;                        // +0x6bf
    u8 reserved6C0[0x28] = {};                 // +0x6c0
    u8 passTarget[8] = {};                     // +0x6e8: the render pass target object (its address is passed on)
    f32 viewWidth = 0.0f;                      // +0x6f0: mapWidth / (slice + 1)
    f32 viewHeight = 0.0f;                     // +0x6f4
    f32 viewMinX = 0.0f;                       // +0x6f8: viewWidth > 0 ? 0 : viewWidth
    f32 viewMinY = 0.0f;                       // +0x6fc
    f32 viewMaxX = 0.0f;                       // +0x700: max(viewWidth, 0)
    f32 viewMaxY = 0.0f;                       // +0x704
    u64 cleared708[8] = {};                    // +0x708: cleared per cascade
    u64 bindAddress = 0;                       // +0x748: the address of reserved5E0 (set per cascade)
    u8 flags750 = 0;                           // +0x750: ShadowTargetFlag
    u8 layerCount = 0;                         // +0x751: after cascade layerCount - 1 the sampled view is the last depth view
    u8 layersPerSlice = 0;                     // +0x752: with ShadowTargetFlag::SliceByLayers
    u8 reserved753[5] = {};                    // +0x753

    /// Brings the target's texture views up to date for the cascade count (the sampled depth view's descriptors and
    /// the texture manager's registration; with one cascade and viewDescriptorSync bit 0 clear, only the default view).
    void SyncViews(s32 cascadeCount);
    /// Makes the sampled view show the graphics system's texture (GetSampledViewSource; f_80494020).
    void SyncSampledView();
    /// Refreshes the target's description from the graphics system's (engine function, not ported).
    void RefreshDescription();
    /// Sets the target up for drawing cascade k: the reallocation when flagged,
    /// the layer and slice, the view size and bounds, the viewport, the record's scissor rectangle (with
    /// scissorEnabled), the render target with its clear (`clear` bit 0: depth and stencil).
    void BeginCascade(agl::JobHolder* pHolder, s32 cascade, const nn::util::Float2& scissorOffset,
                      const nn::util::Float2& scissorScale, u32 clear);
    /// The layer count the depth array needs (engine function, not ported).
    s32 GetNeededLayerCount();
    /// Releases the target's textures before a reallocation (engine function, not ported).
    void Release();
    /// Turns the cascades' depth array into a variance shadow map (finishMode 1, after the cascades): the "vsm"
    /// target (as many layers as the depth array), then per layer three fullscreen passes of the VSM program
    /// (moments, a horizontal blur into a temporary, a vertical blur back), and the sampled view pointed at the
    /// VSM target's view.
    void DrawVarianceShadowMap(agl::JobHolder* pHolder);
    /// Draws the depth array's textures at half and quarter size, those that are bound (pass_shadow_reduce_depth)
    void DrawReduced(agl::DrawHolder& holder);
    /// The end of the VSM pass (engine function, not ported).
    void FinishVarianceShadowMap();
    /// Ends cascade k: the holder's target stack popped (once, then the target on top), its state reset; a barrier
    /// when barrierWord is set; after the last layer the sampled view is the depth array's view.
    void EndCascade(agl::JobHolder* pHolder, s32 cascade);
};
static_assert(sizeof(SunShadowTarget) == 0x758);
static_assert(NN_OFFSETOF(SunShadowTarget, finishMode) == 0x50);
static_assert(NN_OFFSETOF(SunShadowTarget, mapWidth) == 0x70);
static_assert(NN_OFFSETOF(SunShadowTarget, mapHeight) == 0x90);
static_assert(NN_OFFSETOF(SunShadowTarget, reduceFilter) == 0xb0);
static_assert(NN_OFFSETOF(SunShadowTarget, viewDescriptorSync) == 0xd0);
static_assert(NN_OFFSETOF(SunShadowTarget, keyVariant) == 0xf0);
static_assert(NN_OFFSETOF(SunShadowTarget, viewOverride) == 0x110);
static_assert(NN_OFFSETOF(SunShadowTarget, scissorEnabled) == 0x130);
static_assert(NN_OFFSETOF(SunShadowTarget, secondTextureBound) == 0x150);
static_assert(NN_OFFSETOF(SunShadowTarget, cascadeCountCopy) == 0x170);
static_assert(NN_OFFSETOF(SunShadowTarget, thirdTextureBound) == 0x190);
static_assert(NN_OFFSETOF(SunShadowTarget, cascadeCountThird) == 0x1b0);
static_assert(NN_OFFSETOF(SunShadowTarget, scissorMargin) == 0x1d0);
static_assert(NN_OFFSETOF(SunShadowTarget, pSampledView) == 0x1d8);
static_assert(NN_OFFSETOF(SunShadowTarget, pDepthArray) == 0x1e0);
static_assert(NN_OFFSETOF(SunShadowTarget, depthView) == 0x1e8);
static_assert(NN_OFFSETOF(SunShadowTarget, pVsmTarget) == 0x2e0);
static_assert(NN_OFFSETOF(SunShadowTarget, vsmView) == 0x2e8);
static_assert(NN_OFFSETOF(SunShadowTarget, pDepthBlock) == 0x3e0);
static_assert(NN_OFFSETOF(SunShadowTarget, secondTexture) == 0x3e8);
static_assert(NN_OFFSETOF(SunShadowTarget, pBlock4E0) == 0x4e0);
static_assert(NN_OFFSETOF(SunShadowTarget, thirdTexture) == 0x4e8);
static_assert(NN_OFFSETOF(SunShadowTarget, reserved5E0) == 0x5e0);
static_assert(NN_OFFSETOF(SunShadowTarget, depthArrayQuery) == 0x5e8);
static_assert(NN_OFFSETOF(SunShadowTarget, barrierWord) == 0x5f8);
static_assert(NN_OFFSETOF(SunShadowTarget, minLayers) == 0x62c);
static_assert(NN_OFFSETOF(SunShadowTarget, allocArg) == 0x631);
static_assert(NN_OFFSETOF(SunShadowTarget, dirty) == 0x6b8);
static_assert(NN_OFFSETOF(SunShadowTarget, layer) == 0x6bc);
static_assert(NN_OFFSETOF(SunShadowTarget, slice) == 0x6be);
static_assert(NN_OFFSETOF(SunShadowTarget, passTarget) == 0x6e8);
static_assert(NN_OFFSETOF(SunShadowTarget, viewWidth) == 0x6f0);
static_assert(NN_OFFSETOF(SunShadowTarget, viewMaxY) == 0x704);
static_assert(NN_OFFSETOF(SunShadowTarget, cleared708) == 0x708);
static_assert(NN_OFFSETOF(SunShadowTarget, bindAddress) == 0x748);
static_assert(NN_OFFSETOF(SunShadowTarget, flags750) == 0x750);
static_assert(NN_OFFSETOF(SunShadowTarget, layerCount) == 0x751);
static_assert(NN_OFFSETOF(SunShadowTarget, layersPerSlice) == 0x752);

struct SunShadow;

/// What the cascade callback is called with (0x18 bytes)
struct ShadowCascadeArg {
    s32 cascade = 0;                       // +0x00
    SunShadow* pShadow = nullptr;          // +0x08
    agl::JobHolder* pHolder = nullptr;   // +0x10
};
static_assert(sizeof(ShadowCascadeArg) == 0x18);

/// The callable the cascade caller invokes once per cascade (embedded in SunShadow, 0x20 bytes): a bound member
/// function of the shadow module that records one cascade's jobs.
struct ShadowCascadeCallback {
    const void* pVtable = nullptr;         // +0x00: the callable's class vtable
    const void* pModule = nullptr;         // +0x08: the shadow module the function runs on
    ShadowMemberFunction function = {};    // +0x10: the module's cascade job call

    /// The callable's class and the module's cascade job call as it holds it (engine constants)
    static const void* GetClass();
    static ShadowMemberFunction GetCascadeJobCall();

    /// Calls the function on the module (the callable's virtual function; engine function, not ported here).
    void Invoke(ShadowCascadeArg* pArg) const;
};
static_assert(sizeof(ShadowCascadeCallback) == 0x20);
static_assert(NN_OFFSETOF(ShadowCascadeCallback, function) == 0x10);

struct SunShadow;

/// The sun shadow's cull class functions (SunShadow::boxTest / sphereTest, pointers to member as the engine stores
/// them): which cascades a box (min, max) or a sphere (centre, radius) in world space falls in (bit k: cascade k), the
/// cascades in skipMask left out; arg is the caller's, passed through.
using ShadowCascadeBoxTest = u32 (SunShadow::*)(const ShadowBox& box, u32 arg, u32 skipMask) const;
using ShadowCascadeSphereTest = u32 (SunShadow::*)(const nn::util::Float4& sphere, u32 arg, u32 skipMask) const;
static_assert(sizeof(ShadowCascadeBoxTest) == 0x10);

/// A sun shadow of one view (0x15d0 bytes; the shadow module's pShadows[view]).
struct SunShadow {
    u8 reserved000[0x1c0] = {};                     // +0x000
    ShadowCascadeBoxTest boxTest = nullptr;         // +0x1c0: the cull's box test (SetupCascades picks it)
    ShadowCascadeSphereTest sphereTest = nullptr;   // +0x1d0: the cull's sphere test
    u8 reserved1E0[0x70] = {};                      // +0x1e0
    s32 cascadeCount = 0;                           // +0x250: cascades in use, clamped to 1..recordCount
    u8 reserved254[0x1c] = {};                      // +0x254
    u32 allocArg = 0;                               // +0x270: passed to the target allocation (the override path)
    u8 reserved274[0x3c] = {};                      // +0x274
    ShadowBoundingCalcType boundingCalcType = ShadowBoundingCalcType::Type1;  // +0x2b0: selects the cull class functions
    u8 reserved2B4[0x1c] = {};                      // +0x2b4
    f32 lispsmNearOffset = 0.0f;                    // +0x2d0: the near offset of cascade 0's LiSPSM fit
    u8 reserved2D4[0x1c] = {};                      // +0x2d4
    f32 lispsmFarOffset = 0.0f;                     // +0x2f0: the far offset of the last cascade's LiSPSM fit
    u8 reserved2F4[0x1c] = {};                      // +0x2f4
    s32 mapDivisor = 0;                             // +0x310: divisor of the map size the record fit gets (0 gives 0)
    u8 reserved314[0x1c] = {};                      // +0x314
    f32* pCascadeNear = nullptr;                    // +0x330: the split distances (cascadeCount + 1 entries)
    u8 reserved338[0x20] = {};                      // +0x338
    f32 samePointEpsilon = 0.0f;                    // +0x358: copied to every record
    u8 reserved35C[0x1c] = {};                      // +0x35c
    f32* pMargins = nullptr;                        // +0x378: per cascade near / far margin
    u8 reserved380[8] = {};                         // +0x380
    u32 recordCount = 0;                            // +0x388: records in pRecords (an index at or past it takes record 0)
    u8 reserved38C[4] = {};                         // +0x38c
    ShadowCascadeRecord* pRecords = nullptr;        // +0x390
    SunShadowTarget target = {};                    // +0x398: the render target (0x758 known bytes)
    u8 reservedAF0[0xa38] = {};                     // +0xaf0
    u8 hasLightFit = 0;                             // +0x1528: 1: the light direction was applied to fitState (the type-1
                                                    // class functions take the alternate pair)
    u8 reserved1529[3] = {};                        // +0x1529
    ShadowCascadeFitState fitState = {};            // +0x152c: the light's view and projection
    ShadowCascadeCallback* pCascadeCallback = nullptr;  // +0x15a0: &cascadeCallback
    ShadowCascadeCallback cascadeCallback = {};     // +0x15a8
    u32 debugCascades = 0;                          // +0x15c8: bit k: cascade k is shown, from recordCount on its map
    u8 reserved15CC[4] = {};

    /// Allocates the shadow's splits, margins and records for the cascades (engine function, not ported).
    void AllocateCascades(const s32& cascadeCount, sead::Heap* pHeap);

    /// Draws the cascades: per cascade k (cascadeCount clamped to 1..recordCount) the target set up for it with its
    /// record's scissor pair, the cascade callback, the cascade's end; then the VSM pass when the target's finishMode
    /// is 1.
    void DrawCascades(agl::JobHolder* pHolder);

    /// Fits every cascade's record to its casters (ShadowCascadeRecord::FitToCasters): the texel grid is the map size
    /// over mapDivisor, the first cascade takes lispsmNearOffset and the last lispsmFarOffset.
    void FitCascades();

    /// cascadeCount clamped to 1..recordCount.
    s32 GetClampedCascadeCount() const {
        const s32 count = cascadeCount > 1 ? cascadeCount : 1;
        return count < static_cast<s32>(recordCount) ? count : static_cast<s32>(recordCount);
    }

    /// Clips every cascade's body (k < cascadeCount) by the negation of the plane.
    void ClipCascadeBodies(const nn::util::Float4& plane);

    /// The cascade record of cascade k (an index at or past recordCount is record 0).
    ShadowCascadeRecord& GetRecord(s32 k) const { return pRecords[static_cast<u32>(k) < recordCount ? k : 0]; }

    /// Clamps cascadeCount to 1..recordCount, sets every cascade's record up for its slice of the camera (cascade 0
    /// [split 0, split 1 + margin 0], cascade k [split k - margin k, split k+1 + margin k], no far margin for the
    /// last) and picks the cull class functions by boundingCalcType.
    void SetupCascades(const nn::util::MatrixRowMajor4x3f& cameraView, const nn::util::MatrixRowMajor4x4f& cameraProj);

    // The cull class functions (engine functions, not ported). The plane tests: a box or sphere is in a cascade when it
    // is inside all of the record's planes; the cull inlines this pair when it finds it.
    u32 TestBoxPlanes(const ShadowBox& box, u32 arg, u32 skipMask) const;
    u32 TestSpherePlanes(const nn::util::Float4& sphere, u32 arg, u32 skipMask) const;
    /// ShadowBoundingCalcType::Type0: the plane tests and a bounds accumulation.
    u32 TestBoxBounds(const ShadowBox& box, u32 arg, u32 skipMask) const;
    u32 TestSphereBounds(const nn::util::Float4& sphere, u32 arg, u32 skipMask) const;
    /// ShadowBoundingCalcType::Type1 with hasLightFit.
    u32 TestBoxLightFit(const ShadowBox& box, u32 arg, u32 skipMask) const;
    u32 TestSphereLightFit(const nn::util::Float4& sphere, u32 arg, u32 skipMask) const;
    /// ShadowBoundingCalcType::Type1: the plane tests, then the record's box function merged into its caster boxes
    /// for each cascade that passed.
    u32 TestBoxRecordBounds(const ShadowBox& box, u32 arg, u32 skipMask) const;
    u32 TestSphereRecordBounds(const nn::util::Float4& sphere, u32 arg, u32 skipMask) const;
    /// Any other type: every cascade not skipped.
    u32 TestBoxAll(const ShadowBox& box, u32 arg, u32 skipMask) const;
    u32 TestSphereAll(const nn::util::Float4& sphere, u32 arg, u32 skipMask) const;
};
static_assert(sizeof(SunShadow) == 0x15d0);
static_assert(NN_OFFSETOF(SunShadow, boxTest) == 0x1c0);
static_assert(NN_OFFSETOF(SunShadow, sphereTest) == 0x1d0);
static_assert(NN_OFFSETOF(SunShadow, cascadeCount) == 0x250);
static_assert(NN_OFFSETOF(SunShadow, allocArg) == 0x270);
static_assert(NN_OFFSETOF(SunShadow, boundingCalcType) == 0x2b0);
static_assert(NN_OFFSETOF(SunShadow, lispsmNearOffset) == 0x2d0);
static_assert(NN_OFFSETOF(SunShadow, lispsmFarOffset) == 0x2f0);
static_assert(NN_OFFSETOF(SunShadow, mapDivisor) == 0x310);
static_assert(NN_OFFSETOF(SunShadow, pCascadeNear) == 0x330);
static_assert(NN_OFFSETOF(SunShadow, samePointEpsilon) == 0x358);
static_assert(NN_OFFSETOF(SunShadow, pMargins) == 0x378);
static_assert(NN_OFFSETOF(SunShadow, recordCount) == 0x388);
static_assert(NN_OFFSETOF(SunShadow, pRecords) == 0x390);
static_assert(NN_OFFSETOF(SunShadow, target) == 0x398);
static_assert(NN_OFFSETOF(SunShadow, hasLightFit) == 0x1528);
static_assert(NN_OFFSETOF(SunShadow, fitState) == 0x152c);
static_assert(NN_OFFSETOF(SunShadow, pCascadeCallback) == 0x15a0);
static_assert(NN_OFFSETOF(SunShadow, cascadeCallback) == 0x15a8);
// The target's fields at their SunShadow offsets (SunShadow offset = 0x398 + target offset).
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, finishMode) == 0x3e8);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, mapWidth) == 0x408);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, mapHeight) == 0x428);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, viewDescriptorSync) == 0x468);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, keyVariant) == 0x488);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, viewOverride) == 0x4a8);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, scissorEnabled) == 0x4c8);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, secondTextureBound) == 0x4e8);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, cascadeCountCopy) == 0x508);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, thirdTextureBound) == 0x528);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, scissorMargin) == 0x568);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, pSampledView) == 0x570);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, pDepthArray) == 0x578);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, depthView) == 0x580);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, secondTexture) == 0x780);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, thirdTexture) == 0x880);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, barrierWord) == 0x990);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, flags750) == 0xae8);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, layerCount) == 0xae9);
static_assert(NN_OFFSETOF(SunShadow, target) + NN_OFFSETOF(SunShadowTarget, layersPerSlice) == 0xaea);

// ---- The sun shadow's cascade fit (gsys_SunShadow.cpp) ----------------------------------------------------------

/// Adds the six faces of the body's corner box (as quads) to the other list and makes it current.
void AddShadowBodyBoxFaces(ShadowBody& body);

/// Builds the body of the camera's frustum slice [nearDistance, farDistance]: its eight corners in world space, its
/// diameter and its six faces.
void CalcShadowSliceBody(ShadowBody& body,
                         const nn::util::MatrixRowMajor4x3f& cameraView,
                         const nn::util::MatrixRowMajor4x4f& cameraProj,
                         f32 nearDistance,
                         f32 farDistance);

/// The view of a light looking from eye along dir: at = eye + dir, up made a unit vector; the identity when the
/// direction is zero.
void CalcLightViewLookAt(nn::util::MatrixRowMajor4x3f* pOutView,
                         const nn::util::Float3& eye,
                         const nn::util::Float3& dir,
                         const nn::util::Float3& up);

/// The cascade's light basis (ShadowMatrixCalcType 0 and 1): with ShadowFitFlag::Lit, the view of the light at the
/// fit state view's eye, looking along its -z, its up the camera's forward (-z); otherwise the fit state's view. The
/// projection is the fit state's. Either output may be null.
void CalcCascadeLightBasis(const ShadowCascadeFitState& state,
                           nn::util::MatrixRowMajor4x3f* pOutLightView,
                           nn::util::MatrixRowMajor4x4f* pOutLightProj,
                           const nn::util::MatrixRowMajor4x3f& cameraView);

/// The same for ShadowMatrixCalcType 2: the up is the given vector.
void CalcCascadeLightBasisFixedUp(const ShadowCascadeFitState& state,
                                  nn::util::MatrixRowMajor4x3f* pOutLightView,
                                  nn::util::MatrixRowMajor4x4f* pOutLightProj,
                                  const nn::util::Float3& up);

/// The cull planes of the volume a view and projection bound between the NDC depths nearZ and farZ, added to planes
/// (n . p <= d inside; a plane whose normal is already there only raises that one's d). With a light, a face plane is
/// kept only when it faces the light (n . L > -0.001); with extrude also, each face adds the plane through its edge
/// parallel to the light that bounds the volume along the light.
void BuildCascadePlanes(ShadowCascadePlanes& planes,
                        const nn::util::MatrixRowMajor4x3f& view,
                        const nn::util::MatrixRowMajor4x4f& proj,
                        const nn::util::Float3* pLight,
                        bool extrude,
                        f32 nearZ,
                        f32 farZ);

/// The graphics system's clip depth range (1: 0..1, 0: -1..1); an engine global.
u32 GetGraphicsDepthMode();

/// The shadow texture bias (clip space to texture space) for a depth mode other than 0 and 1; an engine global (the
/// identity in the game).
const nn::util::MatrixRowMajor4x4f& GetShadowTextureBias();

/// The view-space point of the body nearest the viewer (the greatest z), averaged over the vertices within epsilon
/// of it; -FLT_MAX on every axis for an empty body.
nn::util::Float3 CalcShadowBodyNearestPoint(const ShadowBody& body, f32 epsilon, const nn::util::MatrixRowMajor4x3f& view);

/// Grows box by the body's vertices through view, then proj.
void CalcShadowBodyLightBox(ShadowBox* pBox,
                            const ShadowBody& body,
                            const nn::util::MatrixRowMajor4x4f& proj,
                            const nn::util::MatrixRowMajor4x3f& view);

/// Fits the cascade's light projection to its body into planesView / planesProj. Type 0 (typeIndex, an index at or
/// past 3 is 0) first warps the light projection (LiSPSM: warpView / warpProj) toward the camera of cameraView, the
/// near and far distances moved in by the margins; types 1 and 2 (and a warp that cannot be built) fit the plain
/// light projection. Type 2 with ShadowFitFlag::Lit centres the box on the body's diameter and snaps its offset to
/// the texel grid (pTexelGrid[0], pTexelGrid[1]); fitOffset / fitScale give the box within the fitted one.
void FitShadowCascade(ShadowCascadeRecord& record,
                      const nn::util::MatrixRowMajor4x3f& cameraView,
                      u32 typeIndex,
                      const s32* pTexelGrid,
                      f32 nearMargin,
                      f32 farMargin);

/// Sets the cascade record up for the camera's slice [nearDistance, farDistance]: the light basis, the slice body,
/// the camera matrices, the class functions, the fit and the cull planes (lit: the camera slice's planes extruded
/// along the light; otherwise the light basis' box), and the caster boxes emptied.
void SetupShadowCascade(ShadowCascadeRecord& record,
                        const ShadowCascadeFitState& state,
                        const nn::util::MatrixRowMajor4x3f& cameraView,
                        const nn::util::MatrixRowMajor4x4f& cameraProj,
                        f32 nearDistance,
                        f32 farDistance,
                        f32 samePointEpsilon);

/// Refits a lit record (ShadowFitFlag::Lit; others are left) and rebuilds its cull planes from the fitted box, facing
/// the light.
void RefitShadowCascade(ShadowCascadeRecord& record);

// ---- The sun shadow's per-view update (gsys_SunShadow.cpp) -----------------------------------------------------

struct SunShadowModule;

/// A clip plane node of DepthShadowParam: its normal (normalised before use) and d.
struct DepthShadowClipPlaneParam {
    nn::util::Float3 normal = {};  // +0x00
    f32 d = 0.0f;                  // +0x0c
    u8 reserved10[0x18] = {};      // +0x10
};
static_assert(sizeof(DepthShadowClipPlaneParam) == 0x28);

/// A float node of DepthShadowParam (its value, then the next node's head).
struct DepthShadowFloatParam {
    f32 value = 0.0f;          // +0x00
    u8 reserved04[0x1c] = {};  // +0x04
};
static_assert(sizeof(DepthShadowFloatParam) == 0x20);

/// The shadow module's parameters ([SunShadowModule+8]: parameter nodes, 0x20 bytes each, the value at +0x18; the
/// offsets here are the values'). The fields the sun shadow's update and bind read.
/// A cascade's nodes of DepthShadowParam
struct DepthShadowCascadeParam {
    f32 skipLimit = 0.0f;       // +0x00: "depth_shadow_refvalue_threshold_%d"
    u8 reserved04[0x1c] = {};   // +0x04
    s32 matrixCalcType = 0;     // +0x20: "depth_shadow_mtx_calc_type_%d"
    u8 reserved24[0x1c] = {};   // +0x24
};
static_assert(sizeof(DepthShadowCascadeParam) == 0x40);

struct DepthShadowParam {
    u8 reserved000[0x4e0] = {};                    // +0x0
    u8 enableSunShadow = 0;                        // +0x4e0: 1 (with createDepthShadow): on
    u8 reserved4E1[0x1f] = {};                     // +0x4e1
    u8 drawShadowEntries = 0;                      // +0x500: 1: the other shadow entries are drawn before the sun's
    u8 reserved501[0x1f] = {};                     // +0x501
    u8 enableStaticDepthShadow = 0;                // +0x520: 1: the static depth shadow pass (with the module's)
    u8 reserved521[0xdf] = {};                     // +0x521
    u8 writeLightDirection = 0;                    // +0x600: 1: the light direction to pLightReceiver
    u8 reserved601[0x5f] = {};                     // +0x601
    u8 freeSsOcclusion = 0;                        // +0x660: 1: the occlusion's texture is given back after its last use
    u8 reserved661[0x1df] = {};                    // +0x661
    u8 enableShadowMaskPresets = 0;                // +0x840: 1: the shadow mask takes its presets
    u8 reserved841[0x1ff] = {};                    // +0x841
    u8 createDepthShadow = 0;                      // +0xa40: "create_depth_shadow"
    u8 reservedA41[0x1f] = {};                     // +0xa41
    u8 createMaskedLight = 0;                      // +0xa60: "create_masked_light"
    u8 reservedA61[0x1f] = {};                     // +0xa61
    u8 createStaticDepthShadow = 0;                // +0xa80: "create_static_depth_shadow"
    u8 reservedA81[0xbf] = {};                     // +0xa81
    u8 createLightPrePass = 0;                     // +0xb40: "create_light_pre_pass"
    u8 reservedB41[0x1f] = {};                     // +0xb41
    u8 createShadowPrePass = 0;                    // +0xb60: "create_shadow_pre_pass"
    u8 reservedB61[0x5f] = {};                     // +0xb61
    u8 createSsOcclusion = 0;                      // +0xbc0: "create_ssocclusion" (bit 0)
    u8 reservedBC1[0x1df] = {};                    // +0xbc1
    u8 createShadowMask = 0;                       // +0xda0: "create_shadow_mask"
    u8 reservedDA1[0x247] = {};                    // +0xda1
    u32 unkFE8 = 0;                                // +0xfe8: the static depth shadow's
    u32 unkFEC = 0;                                // +0xfec
    u8 reservedFF0[0x8d8] = {};                    // +0xff0
    s32 unk18C8 = 0;                               // +0x18c8: the static depth shadow's (1 and 2 kept, else 0)
    u8 reserved18CC[0x1c] = {};                    // +0x18cc
    u32 unk18E8 = 0;                               // +0x18e8
    u8 reserved18EC[0x1c] = {};                    // +0x18ec
    u32 unk1908 = 0;                               // +0x1908
    u8 reserved190C[0xac] = {};                    // +0x190c
    f32 unk19B8 = 0.0f;                            // +0x19b8: the static depth shadow's unkE24
    u8 reserved19BC[0x1c] = {};                    // +0x19bc
    f32 unk19D8 = 0.0f;                            // +0x19d8: its unkE28
    u8 reserved19DC[0x1c] = {};                    // +0x19dc
    u8 disableFlags = 0;                           // +0x19f8: bit 0: off
    u8 reserved19F9[0x1f] = {};                    // +0x19f9
    s32 entryMapWidth = 0;                         // +0x1a18: the shadow entries' reference map width (an integer)
    u8 reserved1A1C[0x1c] = {};                    // +0x1a1c
    s32 entryMapHeight = 0;                        // +0x1a38
    u8 reserved1A3C[0x1c] = {};                    // +0x1a3c
    u32 clipPlaneMask = 0;                         // +0x1a58: bit k: clipPlanes[k] clips the bodies
    u8 reserved1A5C[0x1c] = {};                    // +0x1a5c
    u32 clipPlaneNum = 0;                          // +0x1a78: "depth_shadow_ex_clip_plane_num"
    u8 reserved1A7C[0x1c] = {};                    // +0x1a7c
    DepthShadowClipPlaneParam clipPlanes[4] = {};  // +0x1a98
    f32 shadowBias = 0.0f;                         // +0x1b38: the cascade words' bias
    u8 reserved1B3C[0x1c] = {};                    // +0x1b3c
    s32 mapWidth = 0;                              // +0x1b58: the sun shadow's full map size
    u8 reserved1B5C[0x1c] = {};                    // +0x1b5c
    s32 mapHeight = 0;                             // +0x1b78
    u8 reserved1B7C[0x1c] = {};                    // +0x1b7c
    u8 viewMaskEnable = 0;                         // +0x1b98: 1: the view's viewMask bit set
    u8 reserved1B99[0x1f] = {};                    // +0x1b99
    u8 checkOnly = 0;                              // +0x1bb8: "depth_shadow_check_only": the plane tests only
    u8 reserved1BB9[0x1f] = {};                    // +0x1bb9
    u8 multiplyInverseView = 0;                    // +0x1bd8: 1: cascade words times the inverse view
    u8 reserved1BD9[0x1f] = {};                    // +0x1bd9
    u8 viewDescriptorSync = 0;                     // +0x1bf8: the targets'
    u8 reserved1BF9[0x1f] = {};                    // +0x1bf9
    f32 nearFarMargin = 0.0f;                      // +0x1c18: every cascade's margin
    u8 reserved1C1C[0x5c] = {};                    // +0x1c1c
    DepthShadowCascadeParam cascades[4] = {};      // +0x1c78
    u8 reserved1D78[0x20] = {};                    // +0x1d78
    s32 cascadeNum = 0;                            // +0x1d98: "depth_shadow_cascade_num_0"
    u8 reserved1D9C[0x1c] = {};                    // +0x1d9c
    DepthShadowFloatParam cascadeNear[4] = {};     // +0x1db8: "depth_shadow_near_0_%d"
    f32 cascadeFar = 0.0f;                         // +0x1e38: the last split
    u8 reserved1E3C[0x1c] = {};                    // +0x1e3c
    f32 lispsmNearScale = 0.0f;                    // +0x1e58
    u8 reserved1E5C[0x1c] = {};                    // +0x1e5c
    f32 lispsmFarScale = 0.0f;                     // +0x1e78
    u8 reserved1E7C[0xbc] = {};                    // +0x1e7c
    s32 projectionShadowNum = 0;                   // +0x1f38
    u8 reserved1F3C[0x4] = {};                     // +0x1f3c
};
static_assert(sizeof(DepthShadowParam) == 0x1f40);
static_assert(NN_OFFSETOF(DepthShadowParam, createMaskedLight) == 0xa60);
static_assert(NN_OFFSETOF(DepthShadowParam, createStaticDepthShadow) == 0xa80);
static_assert(NN_OFFSETOF(DepthShadowParam, createLightPrePass) == 0xb40);
static_assert(NN_OFFSETOF(DepthShadowParam, createShadowPrePass) == 0xb60);
static_assert(NN_OFFSETOF(DepthShadowParam, freeSsOcclusion) == 0x660);
static_assert(NN_OFFSETOF(DepthShadowParam, createSsOcclusion) == 0xbc0);
static_assert(NN_OFFSETOF(DepthShadowParam, createShadowMask) == 0xda0);
static_assert(NN_OFFSETOF(DepthShadowParam, unkFE8) == 0xfe8);
static_assert(NN_OFFSETOF(DepthShadowParam, unk18C8) == 0x18c8);
static_assert(NN_OFFSETOF(DepthShadowParam, unk1908) == 0x1908);
static_assert(NN_OFFSETOF(DepthShadowParam, unk19B8) == 0x19b8);
static_assert(NN_OFFSETOF(DepthShadowParam, clipPlaneNum) == 0x1a78);
static_assert(NN_OFFSETOF(DepthShadowParam, checkOnly) == 0x1bb8);
static_assert(NN_OFFSETOF(DepthShadowParam, viewDescriptorSync) == 0x1bf8);
static_assert(NN_OFFSETOF(DepthShadowParam, nearFarMargin) == 0x1c18);
static_assert(NN_OFFSETOF(DepthShadowParam, cascades) == 0x1c78);
static_assert(NN_OFFSETOF(DepthShadowParam, cascadeNum) == 0x1d98);
static_assert(NN_OFFSETOF(DepthShadowParam, projectionShadowNum) == 0x1f38);
static_assert(NN_OFFSETOF(DepthShadowParam, enableSunShadow) == 0x4e0);
static_assert(NN_OFFSETOF(DepthShadowParam, enableStaticDepthShadow) == 0x520);
static_assert(NN_OFFSETOF(DepthShadowParam, writeLightDirection) == 0x600);
static_assert(NN_OFFSETOF(DepthShadowParam, createDepthShadow) == 0xa40);
static_assert(NN_OFFSETOF(DepthShadowParam, drawShadowEntries) == 0x500);
static_assert(NN_OFFSETOF(DepthShadowParam, disableFlags) == 0x19f8);
static_assert(NN_OFFSETOF(DepthShadowParam, entryMapWidth) == 0x1a18);
static_assert(NN_OFFSETOF(DepthShadowParam, entryMapHeight) == 0x1a38);
static_assert(NN_OFFSETOF(DepthShadowParam, mapWidth) == 0x1b58);
static_assert(NN_OFFSETOF(DepthShadowParam, mapHeight) == 0x1b78);
static_assert(NN_OFFSETOF(DepthShadowParam, clipPlaneMask) == 0x1a58);
static_assert(NN_OFFSETOF(DepthShadowParam, clipPlanes) == 0x1a98);
static_assert(NN_OFFSETOF(DepthShadowParam, shadowBias) == 0x1b38);
static_assert(NN_OFFSETOF(DepthShadowParam, viewMaskEnable) == 0x1b98);
static_assert(NN_OFFSETOF(DepthShadowParam, multiplyInverseView) == 0x1bd8);
static_assert(NN_OFFSETOF(DepthShadowParam, cascadeNear) == 0x1db8);
static_assert(NN_OFFSETOF(DepthShadowParam, cascadeFar) == 0x1e38);
static_assert(NN_OFFSETOF(DepthShadowParam, lispsmNearScale) == 0x1e58);
static_assert(NN_OFFSETOF(DepthShadowParam, lispsmFarScale) == 0x1e78);

/// A clip plane of the shadow module (SunShadowModule::pClipPlanes): every cascade body is clipped by its negation.
struct ShadowClipPlane {
    nn::util::Float4 plane = {};  // +0x00: (normal, d)
    u8 enabled = 0;               // +0x10: bit 0
    u8 reserved11[3] = {};        // +0x11
};
static_assert(sizeof(ShadowClipPlane) == 0x14);

/// A record of the light direction's receiver (one per view).
struct LightDirectionRecord {
    u8 reserved000[0x2e8] = {};       // +0x0
    void* pTexture = nullptr;         // +0x2e8: a dynamic texture (null: none)
    u8 reserved2F0[0xc58] = {};       // +0x2f0
    u8 isDrawn = 0;                   // +0xf48: cleared at the end of the 3D layer's step 4 (meaning U)
    u8 isFreed = 0;                   // +0xf49: pTexture was given back (meaning U)
    u8 reservedF4A[0x7a] = {};        // +0xf4a
    nn::util::Float3 direction = {};  // +0xfc4: the sun shadow's light direction
    f32 directionW = 0.0f;            // +0xfd0: 0
    u8 reservedFD4[0x4fc] = {};       // +0xfd4
};
static_assert(sizeof(LightDirectionRecord) == 0x14d0);
static_assert(NN_OFFSETOF(LightDirectionRecord, pTexture) == 0x2e8);
static_assert(NN_OFFSETOF(LightDirectionRecord, isDrawn) == 0xf48);
static_assert(NN_OFFSETOF(LightDirectionRecord, direction) == 0xfc4);
static_assert(NN_OFFSETOF(LightDirectionRecord, directionW) == 0xfd0);

/// The light direction's receiver ([SunShadowModule+0x228]).
struct LightDirectionReceiver {
    u8 reserved000[0x1c0] = {};                // +0x0
    u32 recordCount = 0;                       // +0x1c0: a view past it: record 0
    u8 reserved1C4[0x4] = {};                  // +0x1c4
    LightDirectionRecord* pRecords = nullptr;  // +0x1c8: one per view
    u8 reserved1D0[0x78] = {};                 // +0x1d0
    u8 flags = 0;                              // +0x248: bit 0: the direction is written
    u8 reserved249[0x7] = {};                  // +0x249
};
static_assert(sizeof(LightDirectionReceiver) == 0x250);
static_assert(NN_OFFSETOF(LightDirectionReceiver, recordCount) == 0x1c0);
static_assert(NN_OFFSETOF(LightDirectionReceiver, pRecords) == 0x1c8);
static_assert(NN_OFFSETOF(LightDirectionReceiver, flags) == 0x248);

/// The sun light the light source gives (GetSunLight): its per-view directions.
struct SunLight {
    u8 reserved000[0x1d8] = {};                     // +0x0
    u32 directionCount = 0;                         // +0x1d8: a view past it: direction 0
    u8 reserved1DC[0x4] = {};                       // +0x1dc
    const nn::util::Float3* pDirections = nullptr;  // +0x1e0: per view
};
static_assert(sizeof(SunLight) == 0x1e8);
static_assert(NN_OFFSETOF(SunLight, directionCount) == 0x1d8);
static_assert(NN_OFFSETOF(SunLight, pDirections) == 0x1e0);

/// The light source of the shadow module (SunShadowModule::pLightSource; GetSunLight gives its sun light).
struct ShadowLightSource;

/// What UpdateSunLightView gets (0xa0 bytes): the camera's view, its inverse (left zero when it has none) and its
/// projection.
struct SunLightViewArgs {
    nn::util::MatrixRowMajor4x3f view = {};         // +0x00
    nn::util::MatrixRowMajor4x3f inverseView = {};  // +0x30
    nn::util::MatrixRowMajor4x4f projection = {};   // +0x60
};
static_assert(sizeof(SunLightViewArgs) == 0xa0);

/// The first cascade's camera view index of a pipeline (cascade k is view kCascadeCameraViewBase + k).
constexpr u32 kCascadeCameraViewBase = 5;

/// The word every pipeline camera view keeps (a graphics global; engine function, not ported).
const u64* GetCameraViewUserData();

/// SunShadowModule::flags read by the sun shadow.
namespace SunShadowModuleFlag {
constexpr u16 StaticDepthShadow = 1u << 0;  // the static depth shadow pass
constexpr u16 KeepSplits = 1u << 1;        // the splits are the split update's (not the parameters')
constexpr u16 MainCamera = 1u << 3;        // the view is the holder's camera, never the attachment's
constexpr u16 RawLispsmOffsets = 1u << 6;  // the LiSPSM offsets are the scales, not weighted by the light's angle
constexpr u16 AllCascades = 1u << 9;        // the cascade keys draw every cascade's records
constexpr s32 KeyBit19Source = 12;          // into the cascade keys' pass flag bit 19
constexpr u16 FixedMapSize = 1u << 13;      // the map size does not follow the target's
constexpr u16 NoDepthClamp = 1u << 14;      // the cascade keys without the depth clamp
}  // namespace SunShadowModuleFlag

/// A cascade's entry of the shadow module (SunShadowModule::cascadeLimits).
struct ShadowCascadeLimit {
    f32 skipLimit = 0.0f;    // +0x00: the cull skips the cascade for a reference value at or under it
    s32 matrixCalcType = 0;  // +0x04: ShadowMatrixCalcType (the init's)
};
static_assert(sizeof(ShadowCascadeLimit) == 8);

/// A core's pass slot of the shadow module (0x28 bytes): the pass the cascade callbacks call into
struct ShadowPassSlot {
    static constexpr s32 Kind_SunShadow = 5;
    static constexpr s32 Kind_EntryBase = 10;   // the other shadow entry j: 10 + j

    s32 kind = 0;                               // +0x00: Kind_*
    u8 reserved04[4] = {};
    RenderQueue* pQueues = nullptr;            // +0x08: the view's pass queues
    u64 range = 0;                              // +0x10: start 0, count -1 (the whole queue)
    RmViewRecord* pView = nullptr;              // +0x18: the view whose passes the cascade jobs call
    u8 isEntry = 0;                             // +0x20: 1: an other shadow entry's
    u8 reserved21[7] = {};
};
static_assert(sizeof(ShadowPassSlot) == 0x28);
static_assert(NN_OFFSETOF(ShadowPassSlot, pView) == 0x18);

/// The object of an other shadow entry (an engine object): the views it is drawn into, its map size and table slot
struct ShadowEntryObject {
    u8 reserved000[0xf8] = {};
    u16 textureSlot = 0;                        // +0xf8: <= 0xd: its depth map bound at 0x1e + it
    u8 reserved0FA[0x96] = {};
    u32 viewMask = 0;                           // +0x190: bit v: drawn into view v
    u8 reserved194[4] = {};
    s32 mapWidth = 0;                           // +0x198: an integer
    s32 mapHeight = 0;                          // +0x19c

    /// The object's kind (its virtual function; engine, not ported)
    s32 GetKind() const;
    /// The kind whose depth maps are bound into the views (an engine global; not ported)
    static s32 GetBoundKind();
};
static_assert(NN_OFFSETOF(ShadowEntryObject, textureSlot) == 0xf8);
static_assert(NN_OFFSETOF(ShadowEntryObject, viewMask) == 0x190);
static_assert(NN_OFFSETOF(ShadowEntryObject, mapWidth) == 0x198);
static_assert(NN_OFFSETOF(ShadowEntryObject, mapHeight) == 0x19c);

/// An other shadow entry of the module (0x68 bytes): its shadows (one per view) and its object
struct ShadowEntry {
    static constexpr s32 InitCount = 14;

    /// Sets the entry up for the views (engine function, not ported).
    void Init(u32 viewCount, SunShadowModule& module, sead::Heap* pHeap);

    u32 shadowCount = 0;                        // +0x00: a view at or past it takes shadow 0
    u8 reserved04[4] = {};
    SunShadow* pShadows = nullptr;              // +0x08
    u32 unk10 = 0;                              // +0x10
    u8 reserved14[4] = {};
    u64 unk18 = 0;                              // +0x18
    u32 unk20 = 0;                              // +0x20
    u8 reserved24[4] = {};
    u64 unk28 = 0;                              // +0x28
    ShadowEntryObject* pObject = nullptr;       // +0x30: null: skipped
    u8 unk38 = 0;                               // +0x38
    u8 reserved39[3] = {};
    u32 unk3C[6] = {};                          // +0x3c
    u8 unk54 = 0;                               // +0x54
    u8 reserved55[3] = {};
    f32 unk58 = 1.0f;                           // +0x58
    f32 unk5C = 100.0f;                         // +0x5c
    f32 unk60 = 1.0f;                           // +0x60
    f32 unk64 = 0.7f;                           // +0x64
};
static_assert(sizeof(ShadowEntry) == 0x68);
static_assert(NN_OFFSETOF(ShadowEntry, pObject) == 0x30);

/// The shadow module (the scene's; engine layout over the fields the sun shadow's update and bind and the pass setup
/// read).
using ShadowStringParam = agl::utl::Parameter<sead::FixedSafeString<0x20>>;
static_assert(sizeof(ShadowStringParam) == 0x48);

/// The projector of a projection shadow (an environment object; engine layout over the fields read)
struct ShadowProjector {
    u8 reserved000[0x138] = {};
    nn::util::Float3 position = {};                        // +0x138
    u8 reserved144[0x1c] = {};
    nn::util::Float3 target = {};                          // +0x160: the projector looks at it
    u8 reserved16C[0x13c] = {};
    nn::util::MatrixRowMajor4x4f viewProj = {};            // +0x2a8
};
static_assert(NN_OFFSETOF(ShadowProjector, position) == 0x138);
static_assert(NN_OFFSETOF(ShadowProjector, target) == 0x160);
static_assert(NN_OFFSETOF(ShadowProjector, viewProj) == 0x2a8);

/// A shadow picture projected into the scene: the projector's matrix with a bias (scale, rotation, translation) that
/// can scroll, turn and swing over time.
struct ProjectionShadow : agl::utl::IParameterIO {
    ProjectionShadow();

    /// Moves the scroll, the rotation and the swing on by `frames` and rebuilds the bias matrix.
    void Animate(f32 frames);
    /// The bias matrix of the parameters and the animation's state.
    void UpdateBiasMatrix();
    /// The shadow's matrices and direction from its projector.
    void UpdateProjection();

    ShadowTextureSampler sampler;                          // +0x1c0
    nn::util::MatrixRowMajor4x3f biasMatrix = {};          // +0x2b8
    nn::util::Float2 scroll = {};                          // +0x2e8
    f32 rotation = 0.0f;                                   // +0x2f0
    nn::util::Float2 swing = {};                           // +0x2f4
    nn::util::Float2 swingAngle = {};                      // +0x2fc
    u8 reserved304[4] = {};
    agl::utl::IParameterObj params;                        // +0x308: "projection_shadow_%d"
    u8 reserved340[0x20] = {};
    ProjectionShadow* pOwner = nullptr;                    // +0x360: the parameters' change listener's shadow
    agl::utl::Parameter<nn::util::Float2> biasScale;       // +0x368
    agl::utl::Parameter<nn::util::Float2> animTransVel;    // +0x388: the scroll, per 60 frames
    agl::utl::Parameter<s32> animSwingCycleX;              // +0x3a8: frames; under 2: no swing
    agl::utl::Parameter<s32> animSwingCycleY;              // +0x3c8
    agl::utl::Parameter<nn::util::Float2> animSwingAmplitude;// +0x3e8
    agl::utl::Parameter<nn::util::Float2> biasTrans;       // +0x408
    agl::utl::Parameter<f32> animRotSpeed;                 // +0x428: radians per 60 frames
    agl::utl::Parameter<f32> biasRotate;                   // +0x448
    agl::utl::Parameter<u8> repeat;                        // +0x468: 0: the picture is not repeated
    u8 unk488 = 0;                                         // +0x488
    u8 reserved489[3] = {};
    u32 unk48C[2] = {};                                    // +0x48c
    u8 reserved494[4] = {};
    ShadowProjector* pProjector = nullptr;                 // +0x498: projName's; null: off
    ShadowStringParam projName;                            // +0x4a0
    agl::utl::Parameter<f32> density;                      // +0x4e8
    agl::utl::Parameter<f32> densityDrc;                   // +0x508
    agl::utl::Parameter<u8> useDensityDrc;                 // +0x528
    nn::util::Float4 uvRows[3] = {};                       // +0x548: worldToTexture's rows x, y, w
    nn::util::MatrixRowMajor4x4f worldToTexture = {};      // +0x578: the bias matrix by the projector's
    nn::util::Float3 direction = {};                       // +0x5b8: the projector's, unit length
    u8 reserved5C4[8] = {};
    f32 animationRate = 0.0f;                              // +0x5cc
    u8 enabled = 0;                                        // +0x5d0: it has a projector and a texture
    u8 animated = 0;                                       // +0x5d1
    u8 reserved5D2[6] = {};
};
static_assert(sizeof(ProjectionShadow) == 0x5d8);
static_assert(NN_OFFSETOF(ProjectionShadow, sampler) == 0x1c0);
static_assert(NN_OFFSETOF(ProjectionShadow, biasMatrix) == 0x2b8);
static_assert(NN_OFFSETOF(ProjectionShadow, scroll) == 0x2e8);
static_assert(NN_OFFSETOF(ProjectionShadow, swingAngle) == 0x2fc);
static_assert(NN_OFFSETOF(ProjectionShadow, params) == 0x308);
static_assert(NN_OFFSETOF(ProjectionShadow, pOwner) == 0x360);
static_assert(NN_OFFSETOF(ProjectionShadow, animTransVel) == 0x388);
static_assert(NN_OFFSETOF(ProjectionShadow, animSwingCycleY) == 0x3c8);
static_assert(NN_OFFSETOF(ProjectionShadow, animSwingAmplitude) == 0x3e8);
static_assert(NN_OFFSETOF(ProjectionShadow, biasTrans) == 0x408);
static_assert(NN_OFFSETOF(ProjectionShadow, animRotSpeed) == 0x428);
static_assert(NN_OFFSETOF(ProjectionShadow, biasRotate) == 0x448);
static_assert(NN_OFFSETOF(ProjectionShadow, repeat) == 0x468);
static_assert(NN_OFFSETOF(ProjectionShadow, unk488) == 0x488);
static_assert(NN_OFFSETOF(ProjectionShadow, pProjector) == 0x498);
static_assert(NN_OFFSETOF(ProjectionShadow, projName) == 0x4a0);
static_assert(NN_OFFSETOF(ProjectionShadow, density) == 0x4e8);
static_assert(NN_OFFSETOF(ProjectionShadow, densityDrc) == 0x508);
static_assert(NN_OFFSETOF(ProjectionShadow, useDensityDrc) == 0x528);
static_assert(NN_OFFSETOF(ProjectionShadow, uvRows) == 0x548);
static_assert(NN_OFFSETOF(ProjectionShadow, worldToTexture) == 0x578);
static_assert(NN_OFFSETOF(ProjectionShadow, direction) == 0x5b8);
static_assert(NN_OFFSETOF(ProjectionShadow, animationRate) == 0x5cc);
static_assert(NN_OFFSETOF(ProjectionShadow, animated) == 0x5d1);

/// The view block's members of the projection shadows
constexpr s32 ViewBlockProjectionTextureMember = 5;   // two 3x4 matrices: world to texture
constexpr s32 ViewBlockProjectionWeightMember = 6;    // a vec4: the two shadows' weights

/// Writes the two projection shadows' matrices and weights into a view's block.
void WriteViewProjectionTextures(const agl::UniformBlock& block, const nn::util::MatrixRowMajor4x3f& texture0,
                                 const nn::util::MatrixRowMajor4x3f& texture1, f32 weight0, f32 weight1);

/// The scene's textures of the projection shadows (engine layout over the fields read)
struct ProjectionShadowTextures {
    static constexpr u32 Count = 2;   // a shadow at or past it takes the first

    u8 reserved000[0x3b8] = {};
    ShadowViewSource views[Count];                         // +0x3b8
    const void* pTextures[Count] = {};                     // +0x538: null: no texture, the shadow is off
};
static_assert(NN_OFFSETOF(ProjectionShadowTextures, views) == 0x3b8);
static_assert(NN_OFFSETOF(ProjectionShadowTextures, pTextures) == 0x538);

/// A view's record of the screen space occlusion
struct ScreenSpaceOcclusionRecord {
    void* pTexture = nullptr;     // +0x000: a dynamic texture (null: none)
    u8 reserved008[0x6f8] = {};
};
static_assert(sizeof(ScreenSpaceOcclusionRecord) == 0x700);

/// The screen space occlusion's object
struct ScreenSpaceOcclusion : agl::utl::ParameterList {
    ScreenSpaceOcclusion();   // (engine function, not ported)
    void Init(u32 viewCount, sead::Heap* pHeap);   // (engine function, not ported)

    u8 reserved048[0x178] = {};
    u32 recordCount = 0;                                         // +0x1c0: a view past it: record 0
    u8 reserved1C4[4] = {};
    ScreenSpaceOcclusionRecord* pRecords = nullptr;              // +0x1c8: one per view
    u8 reserved1D0[0x2a0] = {};
    agl::utl::IParameterObj params;                              // +0x470: "ssao_parameter"
    u8 reserved4A8[0x348] = {};
};
static_assert(sizeof(ScreenSpaceOcclusion) == 0x7f0);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, pRecords) == 0x1c8);
static_assert(NN_OFFSETOF(ScreenSpaceOcclusion, params) == 0x470);

struct ShadowMaskView;

struct ShadowMask {
    static constexpr u8 Flag_On = 1u << 0;
    static constexpr u8 Flag_Reduced = 1u << 1;          // the depth is the half size one
    static constexpr u8 Flag_WholeTextureB = 1u << 2;

    static constexpr u32 InitSize = 0x80;

    ShadowMask();   // (engine function, not ported)
    void Init(u32 viewCount, u32 size, sead::Heap* pHeap);   // (engine function, not ported)

    /// Takes the preset shapes as the frame's shapes.
    void ApplyPresets();
    /// Darkens the target by the frame's shapes (pass_shadow_mask_temp_draw)
    void Draw(agl::DrawHolder& holder, u32 viewSlot, agl::RenderBuffer& target, const agl::RenderTargetDepth& depth,
              const agl::RegisteredTextureData& depthTexture);

    /// A sphere, or a capsule of two ends (0x2c bytes)
    struct Shape {
        static constexpr s32 Type_Sphere = 0;
        static constexpr s32 Type_Capsule = 1;

        s32 type = Type_Sphere;                            // +0x00
        nn::util::Float3 position = {};                    // +0x04
        f32 radius = 0.0f;                                 // +0x10
        f32 length = 0.0f;                                 // +0x14: 0 in a preset: a sphere
        nn::util::Float4 color = {};                       // +0x18
        f32 unk28 = 0.0f;                                  // +0x28
    };
    /// Adds a shape to the frame's (nothing past maxShapeCount)
    void AddSphere(const nn::util::Float3& position, const nn::util::Float4& color, f32 radius, f32 unk28);
    void AddCapsule(const nn::util::Float3& position, const nn::util::Float4& color, f32 radius, f32 length, f32 unk28);

    u8 reserved000[8] = {};
    s32 maxShapeCount = 0;                                 // +0x08
    u8 reserved00C[4] = {};
    s32 viewCount = 0;                                     // +0x10: a view at or past it is the first
    u8 reserved014[4] = {};
    ShadowMaskView* pViews = nullptr;                      // +0x18
    u32 shapeCapacity = 0;                                 // +0x20: a shape at or past it is the first
    u8 reserved024[4] = {};
    Shape* pShapes = nullptr;                              // +0x28
    agl::VertexArray quadVertices;                         // +0x30
    agl::VertexArray sphereVertices;                       // +0x210
    agl::VertexArray capsuleVertices;                      // +0x3f0
    u8 enabled = 0;                                        // +0x5d0: Flag_*
    u8 reserved5D1[3] = {};
    f32 unk5D4 = 0.0f;                                     // +0x5d4
    s32 shapeCount = 0;                                    // +0x5d8
    u8 reserved5DC[4] = {};
    u8 usePresets = 0;                                     // +0x5e0: bit 0
    u8 reserved5E1[3] = {};
    f32 presetUnk5D4 = 0.0f;                               // +0x5e4
    s32 presetCount = 0;                                   // +0x5e8
    u8 reserved5EC[4] = {};
    u32 presetCapacity = 0;                                // +0x5f0
    u8 reserved5F4[4] = {};
    const Shape* pPresets = nullptr;                       // +0x5f8

private:
    Shape* NewShape(s32 type, const nn::util::Float3& position, f32 radius);
    void DrawShapes(agl::DrawHolder& holder, ShadowMaskView& view);
    void DrawOntoView(agl::DrawHolder& holder, ShadowMaskView& view);
};
static_assert(sizeof(ShadowMask::Shape) == 0x2c);
static_assert(sizeof(ShadowMask) == 0x600);
static_assert(NN_OFFSETOF(ShadowMask, viewCount) == 0x10);
static_assert(NN_OFFSETOF(ShadowMask, pViews) == 0x18);
static_assert(NN_OFFSETOF(ShadowMask, quadVertices) == 0x30);
static_assert(NN_OFFSETOF(ShadowMask, capsuleVertices) == 0x3f0);
static_assert(NN_OFFSETOF(ShadowMask, shapeCapacity) == 0x20);
static_assert(NN_OFFSETOF(ShadowMask, pShapes) == 0x28);
static_assert(NN_OFFSETOF(ShadowMask, enabled) == 0x5d0);
static_assert(NN_OFFSETOF(ShadowMask, usePresets) == 0x5e0);
static_assert(NN_OFFSETOF(ShadowMask, pPresets) == 0x5f8);

/// What drawing the mask keeps of a view
struct ShadowMaskView {
    agl::UniformBlock block;                               // +0x000
    u32 sphereCapacity = 0;                                // +0x088: a shape at or past it is the first
    u8 unk08c[4] = {};
    const agl::UniformBlock* pSpheres = nullptr;           // +0x090
    u32 capsuleCapacity = 0;                               // +0x098
    u8 unk09c[4] = {};
    const agl::UniformBlock* pCapsules = nullptr;          // +0x0a0
    u8 depthSampler[0xf8] = {};                            // +0x0a8
    u8 maskSampler[0xf8] = {};                             // +0x1a0
    agl::TargetData colorTarget;                           // +0x298
    agl::RenderBuffer buffer;                              // +0x3a0
    void* pTexture = nullptr;                              // +0x408: the picture, null between the draws
    agl::TargetData depthTarget;                           // +0x410: a copy of the view's

    void SetUpTargets(agl::DrawHolder& holder, const agl::RenderTargetDepth& depthSource);
};
static_assert(NN_OFFSETOF(ShadowMaskView, sphereCapacity) == 0x88);
static_assert(NN_OFFSETOF(ShadowMaskView, pCapsules) == 0xa0);
static_assert(NN_OFFSETOF(ShadowMaskView, depthSampler) == 0xa8);
static_assert(NN_OFFSETOF(ShadowMaskView, colorTarget) == 0x298);
static_assert(NN_OFFSETOF(ShadowMaskView, buffer) == 0x3a0);
static_assert(NN_OFFSETOF(ShadowMaskView, pTexture) == 0x408);
static_assert(NN_OFFSETOF(ShadowMaskView, depthTarget) == 0x410);
static_assert(sizeof(ShadowMaskView) == 0x518);

/// The shadow pre-pass parameters (the light direction's receiver)
struct ShadowPrePassParams : LightDirectionReceiver {
    ShadowPrePassParams();   // (engine function, not ported)
    void Init(u32 viewCount, sead::Heap* pHeap);   // (engine function, not ported)

    u8 reserved250[0x3a8] = {};
};
static_assert(sizeof(ShadowPrePassParams) == 0x5f8);

/// What the static depth shadow is set up with
struct StaticDepthShadowArg {
    u32 unk00 = 0x200;
    u32 unk04 = 1;
    u32 unk08 = 0x5a;
    u32 unk0C = 0x15;
    s32 unk10 = 0;
};

/// What the shadow module is set up with
struct ShadowInitArg {
    u8 reserved00[8] = {};
    sead::Heap* pHeap = nullptr;                           // +0x08
};

/// (not ported) The frustum halfway between two
void CalcMiddleFrustum(sead::Frustum& out, const sead::Frustum& a, const sead::Frustum& b);

/// The object that draws the static depth shadow (SunShadowModule::staticShadowDraw)
struct StaticShadowDraw {
    static constexpr u32 Mode_OwnMemory = 2;   // the texture lies in memory of its own; else it lasts for the pass

    u8 reserved000[0x20] = {};
    agl::RenderBuffer buffer;                              // +0x020
    agl::TargetData depthTarget;                           // +0x088
    void* pTexture = nullptr;                              // +0x190: the one that lasts for the pass
    u8 reserved198[0x480 - 0x198] = {};
    u8 sampler[0xf8] = {};                                 // +0x480: on the texture in its own memory
    agl::RegisteredTextureData texture;                    // +0x578
    agl::GPUMemAddress memory{};                           // +0x638: the own memory
    u8 reserved658[0x7fc - 0x658] = {};
    u32 mode = 0;                                          // +0x7fc

    /// The texture of the format and size is drawn to, cleared (pass_static_shadow_depth)
    void Begin(agl::DrawHolder& holder, u8 format, u32 size);
};
static_assert(NN_OFFSETOF(StaticShadowDraw, buffer) == 0x20);
static_assert(NN_OFFSETOF(StaticShadowDraw, depthTarget) == 0x88);
static_assert(NN_OFFSETOF(StaticShadowDraw, pTexture) == 0x190);
static_assert(NN_OFFSETOF(StaticShadowDraw, sampler) == 0x480);
static_assert(NN_OFFSETOF(StaticShadowDraw, texture) == 0x578);
static_assert(NN_OFFSETOF(StaticShadowDraw, memory) == 0x638);
static_assert(NN_OFFSETOF(StaticShadowDraw, mode) == 0x7fc);
static_assert(sizeof(StaticShadowDraw) == 0x800);

struct SunShadowModule {
    static constexpr u16 Flag_StaticDepthShadow = 1u << 0;

    u8 reserved000[0x8] = {};                              // +0x0
    const DepthShadowParam* pParam = nullptr;              // +0x8
    u8 reserved010[0x8] = {};                              // +0x10
    agl::utl::ParameterList paramRoot;                     // +0x18
    u8 reserved060[0x1b0] = {};                            // +0x60
    const EnvObjectSet* pEnvObjects = nullptr;             // +0x210
    ScreenSpaceOcclusion* pSsOcclusion = nullptr;          // +0x218
    ShadowMask* pShadowMask = nullptr;                     // +0x220
    LightDirectionReceiver* pLightReceiver = nullptr;      // +0x228
    f32 frameStep = 0.0f;                                  // +0x230: the frames passed (the projection shadows' step)
    u16 flags = 0;                                         // +0x234: SunShadowModuleFlag
    u8 reserved236[0x2] = {};                              // +0x236
    const ProjectionShadowTextures* pProjectionTextures = nullptr;   // +0x238
    agl::utl::IParameterObj depthShadowParams;             // +0x240: "depth_shadow_parameter_0"
    u32 shadowCount = 0;                                   // +0x278: a view past it: shadow 0
    u8 reserved27C[0x4] = {};                              // +0x27c
    SunShadow* pShadows = nullptr;                         // +0x280: one per view
    s32 cameraStride = 0;                                  // +0x288: camera view + stride * k
    u32 cameraCount = 0;                                   // +0x28c
    sead::DirectCamera* pCameras = nullptr;                // +0x290
    s32 projectionStride = 0;                              // +0x298
    u32 projectionCount = 0;                               // +0x29c
    sead::DirectProjection* pProjections = nullptr;        // +0x2a0
    ShadowCascadeLimit cascadeLimits[4] = {};              // +0x2a8: per cascade (the cull's skip limits)
    ShadowStringParam lightName;                           // +0x2c8
    ShadowStringParam lightType;                           // +0x310
    ShadowLightSource* pLightSource = nullptr;             // +0x358: null: the light points down
    u32 viewEnable = 0;                                    // +0x360: bit (view & 31): on
    u32 viewMask = 0;                                      // +0x364: bit (view & 31)
    u8 cascadeEnable = 0;                                  // +0x368: bit k: cascade k's jobs are called
    u8 reserved369[0x7] = {};                              // +0x369
    u8 overrideEnable = 0;                                 // +0x370: bit 0: the override camera
    s8 overrideShadowView = 0;                             // +0x371: its target is reallocated
    s8 overrideMaskView = 0;                               // +0x372: its viewMask bit cleared
    u8 reserved373[0x1] = {};                              // +0x373
    f32 splitOffset = 0.0f;                                // +0x374
    const sead::Frustum* pOverrideA = nullptr;             // +0x378: the two views' frusta: both set for the override
    const sead::Frustum* pOverrideB = nullptr;             // +0x380
    sead::Frustum overrideFrustum = {};                    // +0x388: between the two
    u32 passSlotCount = 0;                                 // +0x5f8: a core at or past it takes slot 0
    u8 reserved5FC[0x4] = {};                              // +0x5fc
    ShadowPassSlot* pPassSlots = nullptr;                  // +0x600: per core: the pass the cascade jobs call
    u8 staticShadowDraw[0x800] = {};                       // +0x608: the object that draws the static depth shadow
    u32 staticShadowChannel = 0;                           // +0xe08: the static depth shadow key's channel 8 byte
    u8 reservedE0C[0x8] = {};                              // +0xe0c
    s32 staticShadowSize = 0;                              // +0xe14: the static depth shadow map's size
    u8 reservedE18[0xc] = {};                              // +0xe18
    f32 unkE24 = 0.0f;                                     // +0xe24
    f32 unkE28 = 0.0f;                                     // +0xe28
    u8 staticShadowFlags = 0;                              // +0xe2c: & 3: the static depth shadow pass on
    u8 reservedE2D[0x3] = {};                              // +0xe2d
    f32 staticShadowBoxMin[3] = {};                        // +0xe30: an empty box (a min above its max): not drawn
    f32 staticShadowBoxMax[3] = {};                        // +0xe3c
    agl::utl::IParameterObj staticShadowParams;            // +0xe48: "static_depth_shadow_parameter"
    ShadowStringParam staticShadowLightName;               // +0xe80
    ShadowLightSource* pStaticLightSource = nullptr;       // +0xec8: staticShadowLightName's
    u8 reservedED0[0x8] = {};                              // +0xed0
    s32 projectionShadowCount = 0;                         // +0xed8
    u8 reservedEDC[0x4] = {};                              // +0xedc
    ProjectionShadow* pProjectionShadows = nullptr;        // +0xee0
    u32 shadowEntryCount = 0;                              // +0xee8: an index at or past it takes entry 0
    u8 reservedEEC[0x4] = {};                              // +0xeec
    ShadowEntry* pShadowEntries = nullptr;                 // +0xef0: the other shadows
    s32 clipPlaneCount = 0;                                // +0xef8
    u8 reservedEFC[0x4] = {};                              // +0xefc
    ShadowClipPlane* pClipPlanes = nullptr;          // +0xf00

    /// A view's part of the calc: the shadow map's size from the target's rectangle (min x, min y, max x, max y), the
    /// override's frustum when the view is one of its two
    void BeginView(const RmViewRecord& view, const f32 (&targetRect)[4]);
    /// Sets the module up once, at the scene's build: the parts its parameters ask for (the depth shadows, the static
    /// depth shadow, the projection shadows, the screen space occlusion, the masked lights' entries, the shadow mask,
    /// the shadow pre-pass).
    void Init(u32 viewCount, const EnvObjectSet* pEnvObjectSet, const ProjectionShadowTextures* pTextures,
              const ShadowInitArg& arg);
    /// The depth shadows' part: a sun shadow per view with its cascades' splits, margins and matrix types.
    void InitDepthShadow(u32 viewCount, sead::Heap* pHeap);
    /// The shadow entries of the masked lights.
    void InitShadowEntries(u32 viewCount, sead::Heap* pHeap);
    void InitProjectionShadows(sead::Heap* pHeap);
    /// The per-frame update before the views': the projection shadows (animation, matrices, direction, texture), the
    /// shadow mask's presets; the override is cleared.
    void UpdateFrame();
    /// Finds the environment objects the parameters name: the sun's light, the static depth shadow's and each
    /// projection shadow's projector.
    void BindEnvObjects();
    // The set-up's engine calls (not ported)
    void InitPassSlots(sead::Heap* pHeap);
    void InitClipPlanes(u32 count, sead::Heap* pHeap);
    void InitStaticDepthShadow(const StaticDepthShadowArg& arg, sead::Heap* pHeap);
    void AllocateSunShadows(u32 viewCount, sead::Heap* pHeap);
    void AllocateCascadeCameras(u32 viewCount, u32 cascadeCount, sead::Heap* pHeap);
    void AllocateCascadeProjections(u32 viewCount, u32 cascadeCount, sead::Heap* pHeap);
    void FinishInit();

    /// The sun shadow's per-view update (the module's virtual +0x28, per frame and view): the camera, the shadow
    /// target, the override, the light's fit state and direction, the splits, the LiSPSM offsets, the cascades' set
    /// up (SunShadow::SetupCascades), the clip planes and the refits.
    void UpdateSunShadow(const RmViewRecord& element);
    /// The sun shadow pass of a view (the module's per-view pass): with drawShadowEntries the other shadow entries
    /// drawn into the view first (each at a map size from the view's rectangle, its cascades and its depth map bound
    /// into the table at slot 0x1e + its slot); then, when the parameters and viewEnable have the sun shadow on, the
    /// view's shadow (or the override's: then only its depth map is bound): the core's pass slot set to the view, the
    /// target allocated once, the cascades drawn, the depth map (and the bound second and third textures) bound.
    void DrawPass(agl::JobHolder* pHolder, RmViewRecord& view);
    /// Whether DrawPass draws the view's shadows with libs' code alone (no variance shadow map)
    bool IsPassTranslated(const RmViewRecord& view) const;
    /// After the last pass that reads the view's shadows: their textures are given back (sun_shadow_view_end).
    void EndView(agl::JobHolder* pHolder, const RmViewRecord& view, bool releasesAll);
    /// The cascade callback's member function: cascade arg.cascade's jobs (pass 1 + k of the view in the core's pass
    /// slot) when cascadeEnable has it.
    void CallCascadeJobs(ShadowCascadeArg* pArg);
    /// The view phase 2's binding of the view's shadow slots (not ported)
    void BindViewSlots(RmViewRecord& view);
    /// The view phase 3's shadow update of the view (not ported)
    void UpdateViewShadow(RmViewRecord& view);
    /// Binds the view's cascade cameras (after the sun shadow's update, per view): fits the cascades
    /// (SunShadow::FitCascades), then per cascade sets its camera to the record's fitted view, its projection to
    /// the fitted projection (left as it was when one is NaN) and the pipeline's camera view from them.
    void BindCascadeCameras(RmViewRecord& element);

    /// Clip plane i (an index at or past clipPlaneCount is plane 0).
    ShadowClipPlane& GetClipPlane(s32 i) const {
        return pClipPlanes[static_cast<u32>(i) < static_cast<u32>(clipPlaneCount) ? i : 0];
    }
};
static_assert(sizeof(SunShadowModule) == 0xf08);
static_assert(NN_OFFSETOF(SunShadowModule, pParam) == 0x8);
static_assert(NN_OFFSETOF(SunShadowModule, paramRoot) == 0x18);
static_assert(NN_OFFSETOF(SunShadowModule, pEnvObjects) == 0x210);
static_assert(NN_OFFSETOF(SunShadowModule, pSsOcclusion) == 0x218);
static_assert(NN_OFFSETOF(SunShadowModule, pLightReceiver) == 0x228);
static_assert(NN_OFFSETOF(SunShadowModule, pProjectionTextures) == 0x238);
static_assert(NN_OFFSETOF(SunShadowModule, depthShadowParams) == 0x240);
static_assert(NN_OFFSETOF(SunShadowModule, lightName) == 0x2c8);
static_assert(NN_OFFSETOF(SunShadowModule, lightType) == 0x310);
static_assert(NN_OFFSETOF(SunShadowModule, unkE24) == 0xe24);
static_assert(NN_OFFSETOF(SunShadowModule, staticShadowDraw) == 0x608);
static_assert(NN_OFFSETOF(SunShadowModule, staticShadowBoxMin) == 0xe30);
static_assert(NN_OFFSETOF(SunShadowModule, staticShadowBoxMax) == 0xe3c);
static_assert(NN_OFFSETOF(SunShadowModule, staticShadowParams) == 0xe48);
static_assert(NN_OFFSETOF(SunShadowModule, staticShadowLightName) == 0xe80);
static_assert(NN_OFFSETOF(SunShadowModule, projectionShadowCount) == 0xed8);
static_assert(NN_OFFSETOF(SunShadowModule, pProjectionShadows) == 0xee0);
static_assert(NN_OFFSETOF(SunShadowModule, flags) == 0x234);
static_assert(NN_OFFSETOF(SunShadowModule, shadowCount) == 0x278);
static_assert(NN_OFFSETOF(SunShadowModule, pShadows) == 0x280);
static_assert(NN_OFFSETOF(SunShadowModule, cameraStride) == 0x288);
static_assert(NN_OFFSETOF(SunShadowModule, cameraCount) == 0x28c);
static_assert(NN_OFFSETOF(SunShadowModule, pCameras) == 0x290);
static_assert(NN_OFFSETOF(SunShadowModule, projectionStride) == 0x298);
static_assert(NN_OFFSETOF(SunShadowModule, projectionCount) == 0x29c);
static_assert(NN_OFFSETOF(SunShadowModule, pProjections) == 0x2a0);
static_assert(NN_OFFSETOF(SunShadowModule, cascadeLimits) == 0x2a8);
static_assert(NN_OFFSETOF(SunShadowModule, pLightSource) == 0x358);
static_assert(NN_OFFSETOF(SunShadowModule, viewEnable) == 0x360);
static_assert(NN_OFFSETOF(SunShadowModule, viewMask) == 0x364);
static_assert(NN_OFFSETOF(SunShadowModule, cascadeEnable) == 0x368);
static_assert(NN_OFFSETOF(SunShadowModule, overrideEnable) == 0x370);
static_assert(NN_OFFSETOF(SunShadowModule, passSlotCount) == 0x5f8);
static_assert(NN_OFFSETOF(SunShadowModule, pPassSlots) == 0x600);
static_assert(NN_OFFSETOF(SunShadowModule, shadowEntryCount) == 0xee8);
static_assert(NN_OFFSETOF(SunShadowModule, pShadowEntries) == 0xef0);
static_assert(NN_OFFSETOF(SunShadowModule, overrideShadowView) == 0x371);
static_assert(NN_OFFSETOF(SunShadowModule, overrideMaskView) == 0x372);
static_assert(NN_OFFSETOF(SunShadowModule, splitOffset) == 0x374);
static_assert(NN_OFFSETOF(SunShadowModule, pOverrideA) == 0x378);
static_assert(NN_OFFSETOF(SunShadowModule, pOverrideB) == 0x380);
static_assert(NN_OFFSETOF(SunShadowModule, staticShadowChannel) == 0xe08);
static_assert(NN_OFFSETOF(SunShadowModule, staticShadowSize) == 0xe14);
static_assert(NN_OFFSETOF(SunShadowModule, staticShadowFlags) == 0xe2c);
static_assert(NN_OFFSETOF(SunShadowModule, overrideFrustum) == 0x388);
static_assert(NN_OFFSETOF(SunShadowModule, clipPlaneCount) == 0xef8);
static_assert(NN_OFFSETOF(SunShadowModule, pClipPlanes) == 0xf00);

// The engine functions and objects the update calls (not ported).

/// The light source's sun light (its virtual +0x58 with the engine's static light object).
SunLight* GetSunLight(ShadowLightSource* pSource);
/// The sun light's update for a view (its virtual +0x88); its directions are read after it.
void UpdateSunLightView(SunLight* pLight, SunLightViewArgs* pArgs, u32 view);
/// The sun shadow target's allocation (the override's reallocation).
void AllocateSunShadowTarget(SunShadowTarget* pTarget, const void* pArg, s32 cascadeCount, u32 allocArg);
/// The camera and projection of a holder without its own (engine globals).
const sead::Camera& GetDefaultCamera();
sead::Projection& GetDefaultProjection();

/// The light's fit state for a light direction: the light's view at the origin looking along it (its up the x axis
/// crossed with it, or the z axis when that is degenerate), an identity projection looking down -z, ShadowFitFlag::Lit.
void CalcSunLightFit(ShadowCascadeFitState* pState, const nn::util::Float3& lightDir);

// ---- The sun shadow's splits (gsys_SunShadow.cpp) ----------------------------------------------------------------

struct ShadowCalcContext;
/// A view's focus record of SunShadowQuality.
struct SunShadowFocusView {
    f32 focus = 0.0f;          // +0x0: the focus distance
    f32 fovyRatio = 0.0f;      // +0x4: written
    f32 shadowRatio = 0.0f;    // +0x8: the ResoScale's input
    u8 layout = 0;             // +0xc: written: the cascade layout
    u8 layoutCopy = 0;         // +0xd: written: the same
    u8 flags = 0;              // +0xe: bit 0 cleared; bit 1: a soft layout of 2
    u8 reserved00F[0x1] = {};  // +0xf
};
static_assert(sizeof(SunShadowFocusView) == 0x10);
static_assert(NN_OFFSETOF(SunShadowFocusView, focus) == 0x0);
static_assert(NN_OFFSETOF(SunShadowFocusView, fovyRatio) == 0x4);
static_assert(NN_OFFSETOF(SunShadowFocusView, shadowRatio) == 0x8);
static_assert(NN_OFFSETOF(SunShadowFocusView, layout) == 0xc);
static_assert(NN_OFFSETOF(SunShadowFocusView, layoutCopy) == 0xd);
static_assert(NN_OFFSETOF(SunShadowFocusView, flags) == 0xe);

/// The view's depth range (the shadow record's +0x608).
struct ShadowDepthRange {
    u32 flags = 0;               // +0x0: & 0x21 == 1: valid
    u8 reserved004[0x69c] = {};  // +0x4
    f32 depthMax = 0.0f;         // +0x6a0
};
static_assert(sizeof(ShadowDepthRange) == 0x6a4);
static_assert(NN_OFFSETOF(ShadowDepthRange, flags) == 0x0);
static_assert(NN_OFFSETOF(ShadowDepthRange, depthMax) == 0x6a0);

/// The view's environment cascade record: its depth.
struct ShadowDepthSource {
    u8 reserved000[0x7220] = {};  // +0x0
    f32 depth = 0.0f;             // +0x7220
};
static_assert(sizeof(ShadowDepthSource) == 0x7224);
static_assert(NN_OFFSETOF(ShadowDepthSource, depth) == 0x7220);

/// A per-view record of the frame's layout target.
struct ShadowLayoutRecord {
    u8 reserved000[0x1cc] = {};  // +0x0
    u32 layoutCopy = 0;          // +0x1cc
    u32 layout = 0;              // +0x1d0
    u8 reserved1D4[0x5bc] = {};  // +0x1d4
};
static_assert(sizeof(ShadowLayoutRecord) == 0x790);
static_assert(NN_OFFSETOF(ShadowLayoutRecord, layoutCopy) == 0x1cc);
static_assert(NN_OFFSETOF(ShadowLayoutRecord, layout) == 0x1d0);

/// The frame's object that takes the cascade layout per view.
struct ShadowLayoutTarget {
    u8 reserved000[0x220] = {};              // +0x0
    u32 recordCount = 0;                     // +0x220
    u8 reserved224[0x4] = {};                // +0x224
    ShadowLayoutRecord* pRecords = nullptr;  // +0x228
};
static_assert(sizeof(ShadowLayoutTarget) == 0x230);
static_assert(NN_OFFSETOF(ShadowLayoutTarget, recordCount) == 0x220);
static_assert(NN_OFFSETOF(ShadowLayoutTarget, pRecords) == 0x228);

/// SunShadowQuality::flags.
namespace SunShadowQualityFlag {
constexpr u32 ClipPlanes = 1u << 2;     // the camera's side clip planes (with the depth range valid)
constexpr u32 DepthNear = 1u << 3;      // the near from the depth range
constexpr u32 DropLast = 1u << 5;       // a far short of the unclamped one drops the last cascade
constexpr u32 PlainRest = 1u << 6;      // cascades 1.. take matrix calc type 0 (else 1)
constexpr u32 PlainFirst = 1u << 7;     // cascade 0 takes matrix calc type 0 (else 1)
constexpr u32 HalfOffset = 1u << 13;    // the far start farStartHalf and the focus offset 0.5
constexpr u32 Force2 = 1u << 14;
constexpr u32 Force3 = 1u << 15;
constexpr u32 Force2Level = 1u << 16;   // with LowRes: a layout of 2 below quality level 2
constexpr u32 ForceLowRes = 1u << 17;   // sets LowRes
constexpr u32 LowRes = 1u << 18;        // with HalfOffset: the low-res map size
constexpr u32 Force2Soft = 1u << 21;    // a layout of 2 when soft
constexpr u32 ResoScale = 1u << 23;     // the map size scaled by the view's shadow ratio
}  // namespace SunShadowQualityFlag

/// The sun shadow's quality settings (the scene's; engine layout): the split, map size and layout parameters.
struct SunShadowQuality {
    u8 reserved000[0x8] = {};               // +0x0
    ShadowCalcContext* pContext = nullptr;  // +0x8: null: no update
    u32 viewCount = 0;                      // +0x10: a view past it: view 0
    u8 reserved014[0x4] = {};               // +0x14
    SunShadowFocusView* pViews = nullptr;   // +0x18
    u8 refreshTarget = 0;                   // +0x20: 1: the target description refreshed
    u8 qualityLevel = 0;                    // +0x21: the map size row
    u8 reserved022[0x2] = {};               // +0x22
    u32 flags = 0;                          // +0x24: SunShadowQualityFlag
    u8 reserved028[0x8] = {};               // +0x28
    u8 cascadeParams[0x48] = {};             // +0x30: 0x14 per cascade: its margin first
    u16 mapSizes[3][3] = {};                 // +0x78: per level: high, low, low-res
    u8 reserved08A[0x2] = {};               // +0x8a
    nn::util::Float3 lightDirection = {};   // +0x8c
    f32 softness = 0.0f;                    // +0x98
    f32 focusMax = 0.0f;                    // +0x9c
    u8 reserved0A0[0x4] = {};               // +0xa0
    f32 focusOffsetScale = 0.0f;            // +0xa4
    f32 focusOffset = 0.0f;                 // +0xa8
    f32 focusBase = 0.0f;                   // +0xac
    f32 farLerped = 0.0f;                   // +0xb0: written
    f32 farEnd = 0.0f;                      // +0xb4
    f32 farStartHalf = 0.0f;                // +0xb8: the far start with HalfOffset
    f32 farMinOffset = 0.0f;                // +0xbc
    f32 farMargin = 0.0f;                   // +0xc0
    u8 reserved0C4[0x4] = {};               // +0xc4
    f32 farMax = 0.0f;                      // +0xc8: written: max(far, farEnd)
    u8 reserved0CC[0x4] = {};               // +0xcc
    f32 nearMin = 0.0f;                     // +0xd0
    f32 nearMax = 0.0f;                     // +0xd4
    f32 depthNearOffset = 0.0f;             // +0xd8
    f32 midSplit = 0.0f;                    // +0xdc: the middle split's share
    s32 mapWidth = 0;                       // +0xe0: written: the map size
    s32 mapHeight = 0;                      // +0xe4: written: the same
    s32 cascadeCount = 0;                   // +0xe8: read, then written (1 or 3)
    f32 clipOffset = 0.0f;                  // +0xec
    f32 screen = 0.0f;                      // +0xf0: the skip limit's lerp factor
    f32 skipLimitStart = 0.0f;              // +0xf4
    f32 skipLimitEnd = 0.0f;                // +0xf8
    f32 resoScaleMin = 0.0f;                // +0xfc
    f32 resoRatioStart = 0.0f;              // +0x100
    f32 resoRatioEnd = 0.0f;                // +0x104

    /// The view's cascade splits, count, layout and map size (per frame and view, before the sun shadow's update):
    /// the focus record's fovy ratio, the camera's side clip planes, the splits from the focus and the far range,
    /// the sun shadow's cascade count, splits, margins, record calc types and target size and layout, the cascade
    /// skip limits. The engine's debug prints of the values (formatted, then dropped) are left out.
    void UpdateSplits(u32 view, const sead::Frustum& camera, const ShadowDepthRange* pDepthRange,
                      const ShadowDepthSource& depthSource, ShadowLayoutTarget* pLayoutTarget);
    /// The margin of cascade k.
    f32 GetCascadeMargin(s32 k) const {
        f32 margin = 0.0f;
        std::memcpy(&margin, cascadeParams + 0x14 * k, sizeof margin);
        return margin;
    }
};
static_assert(sizeof(SunShadowQuality) == 0x108);
static_assert(NN_OFFSETOF(SunShadowQuality, pContext) == 0x8);
static_assert(NN_OFFSETOF(SunShadowQuality, viewCount) == 0x10);
static_assert(NN_OFFSETOF(SunShadowQuality, pViews) == 0x18);
static_assert(NN_OFFSETOF(SunShadowQuality, refreshTarget) == 0x20);
static_assert(NN_OFFSETOF(SunShadowQuality, qualityLevel) == 0x21);
static_assert(NN_OFFSETOF(SunShadowQuality, flags) == 0x24);
static_assert(NN_OFFSETOF(SunShadowQuality, cascadeParams) == 0x30);
static_assert(NN_OFFSETOF(SunShadowQuality, mapSizes) == 0x78);
static_assert(NN_OFFSETOF(SunShadowQuality, lightDirection) == 0x8c);
static_assert(NN_OFFSETOF(SunShadowQuality, softness) == 0x98);
static_assert(NN_OFFSETOF(SunShadowQuality, focusMax) == 0x9c);
static_assert(NN_OFFSETOF(SunShadowQuality, focusOffsetScale) == 0xa4);
static_assert(NN_OFFSETOF(SunShadowQuality, focusOffset) == 0xa8);
static_assert(NN_OFFSETOF(SunShadowQuality, focusBase) == 0xac);
static_assert(NN_OFFSETOF(SunShadowQuality, farLerped) == 0xb0);
static_assert(NN_OFFSETOF(SunShadowQuality, farEnd) == 0xb4);
static_assert(NN_OFFSETOF(SunShadowQuality, farStartHalf) == 0xb8);
static_assert(NN_OFFSETOF(SunShadowQuality, farMinOffset) == 0xbc);
static_assert(NN_OFFSETOF(SunShadowQuality, farMargin) == 0xc0);
static_assert(NN_OFFSETOF(SunShadowQuality, farMax) == 0xc8);
static_assert(NN_OFFSETOF(SunShadowQuality, nearMin) == 0xd0);
static_assert(NN_OFFSETOF(SunShadowQuality, nearMax) == 0xd4);
static_assert(NN_OFFSETOF(SunShadowQuality, depthNearOffset) == 0xd8);
static_assert(NN_OFFSETOF(SunShadowQuality, midSplit) == 0xdc);
static_assert(NN_OFFSETOF(SunShadowQuality, mapWidth) == 0xe0);
static_assert(NN_OFFSETOF(SunShadowQuality, mapHeight) == 0xe4);
static_assert(NN_OFFSETOF(SunShadowQuality, cascadeCount) == 0xe8);
static_assert(NN_OFFSETOF(SunShadowQuality, clipOffset) == 0xec);
static_assert(NN_OFFSETOF(SunShadowQuality, screen) == 0xf0);
static_assert(NN_OFFSETOF(SunShadowQuality, skipLimitStart) == 0xf4);
static_assert(NN_OFFSETOF(SunShadowQuality, skipLimitEnd) == 0xf8);
static_assert(NN_OFFSETOF(SunShadowQuality, resoScaleMin) == 0xfc);
static_assert(NN_OFFSETOF(SunShadowQuality, resoRatioStart) == 0x100);
static_assert(NN_OFFSETOF(SunShadowQuality, resoRatioEnd) == 0x104);

/// The scene's calc context: the shadow module inside it.
struct ShadowCalcContext {
    u8 reserved000[0xae0] = {};         // +0x0
    SunShadowModule shadowModule = {};  // +0xae0
};
static_assert(sizeof(ShadowCalcContext) == 0x19e8);
static_assert(NN_OFFSETOF(ShadowCalcContext, shadowModule) == 0xae0);

}  // namespace gsys
