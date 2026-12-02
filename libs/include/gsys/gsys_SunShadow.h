#pragma once

#include "gsys/gsys_Cull.h"
#include "gsys/gsys_Shadow.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

// The sun shadow's engine objects: one SunShadow per view (the "F" of the shadow module's depth shadow set), its
// render target, its cascade records and the fit state of the light. Offsets are the engine's; spans nobody reads
// are reservedXXXX arrays. ShadowBody and its polygons (the record's body) are in gsys_Shadow.h.

namespace gsys {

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

/// The sun shadow's render target (embedded in SunShadow at +0x398; the member offsets here are target offsets, the
/// SunShadow offset is +0x398 more). Only the part up to layersPerSlice is known.
struct SunShadowTarget {
    u8 reserved00[0x50] = {};                  // +0x00
    u32 finishMode = 0;                        // +0x50: 1: the VSM pass runs after the cascades
    u8 reserved54[0x1c] = {};                  // +0x54
    s32 mapWidth = 0;                          // +0x70: the shadow map width (set per frame by the split update)
    u8 reserved74[0x1c] = {};                  // +0x74
    s32 mapHeight = 0;                         // +0x90
    u8 reserved94[0x3c] = {};                  // +0x94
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
    u8 reserved191[0x3f] = {};                 // +0x191
    f32 scissorMargin = 0.0f;                  // +0x1d0: widens the scissor rectangle on each side
    u8 reserved1D4[4] = {};                    // +0x1d4
    const void* pSampledView = nullptr;        // +0x1d8: the shadow's sampled texture (depth view, or the VSM view)
    const ShadowDepthArray* pDepthArray = nullptr;  // +0x1e0: the cascades' depth array ("shadow_map_depth")
    u8 depthView[0x68] = {};                   // +0x1e8: the depth array's texture view (descriptor words)
    s32 viewId = -1;                           // +0x250: the texture manager's view id (-1: none)
    u8 reserved254[4] = {};                    // +0x254
    u64 viewDescriptor[4] = {};                // +0x258: descriptor words registered for the view (+0x260 kept)
    u8 viewExtra[0x28] = {};                   // +0x278: the registered view's copied block
    u16 viewFlags2A0 = 0;                      // +0x2a0: copied from the descriptor source
    u8 viewFlags2A2 = 0;                       // +0x2a2: copied from the descriptor source
    u8 reserved2A3[0x31] = {};                 // +0x2a3
    u32 syncFlags = 0;                         // +0x2d4: bit 0 set after the descriptor sync
    u8 reserved2D8[8] = {};                    // +0x2d8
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
};
static_assert(sizeof(SunShadowTarget) == 0x758);
static_assert(NN_OFFSETOF(SunShadowTarget, finishMode) == 0x50);
static_assert(NN_OFFSETOF(SunShadowTarget, mapWidth) == 0x70);
static_assert(NN_OFFSETOF(SunShadowTarget, mapHeight) == 0x90);
static_assert(NN_OFFSETOF(SunShadowTarget, viewDescriptorSync) == 0xd0);
static_assert(NN_OFFSETOF(SunShadowTarget, keyVariant) == 0xf0);
static_assert(NN_OFFSETOF(SunShadowTarget, viewOverride) == 0x110);
static_assert(NN_OFFSETOF(SunShadowTarget, scissorEnabled) == 0x130);
static_assert(NN_OFFSETOF(SunShadowTarget, secondTextureBound) == 0x150);
static_assert(NN_OFFSETOF(SunShadowTarget, cascadeCountCopy) == 0x170);
static_assert(NN_OFFSETOF(SunShadowTarget, thirdTextureBound) == 0x190);
static_assert(NN_OFFSETOF(SunShadowTarget, scissorMargin) == 0x1d0);
static_assert(NN_OFFSETOF(SunShadowTarget, pSampledView) == 0x1d8);
static_assert(NN_OFFSETOF(SunShadowTarget, pDepthArray) == 0x1e0);
static_assert(NN_OFFSETOF(SunShadowTarget, depthView) == 0x1e8);
static_assert(NN_OFFSETOF(SunShadowTarget, viewId) == 0x250);
static_assert(NN_OFFSETOF(SunShadowTarget, viewDescriptor) == 0x258);
static_assert(NN_OFFSETOF(SunShadowTarget, viewExtra) == 0x278);
static_assert(NN_OFFSETOF(SunShadowTarget, viewFlags2A0) == 0x2a0);
static_assert(NN_OFFSETOF(SunShadowTarget, viewFlags2A2) == 0x2a2);
static_assert(NN_OFFSETOF(SunShadowTarget, syncFlags) == 0x2d4);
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

/// The callable the cascade caller invokes once per cascade (embedded in SunShadow, 0x20 bytes): a bound member
/// function of the shadow module that records one cascade's jobs.
struct ShadowCascadeCallback {
    const void* pVtable = nullptr;         // +0x00: the callable's class vtable
    const void* pModule = nullptr;         // +0x08: the shadow module the function runs on
    ShadowMemberFunction function = {};    // +0x10: the module's cascade job call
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
    u8 reserved15C8[8] = {};                        // +0x15c8

    /// Fits every cascade's record to its casters (ShadowCascadeRecord::FitToCasters): the texel grid is the map size
    /// over mapDivisor, the first cascade takes lispsmNearOffset and the last lispsmFarOffset.
    void FitCascades();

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

}  // namespace gsys
