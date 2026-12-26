#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace agl {
class UniformBlock;
struct ViewCamera;
struct ViewFrustumCluster;
namespace lyr {
struct Layer;   // agl_Layer.h
}
}  // namespace agl

namespace sead {
struct CameraView;
class Projection;
struct Frustum;
}  // namespace sead

namespace gsys {

using RenderViewCamera = agl::ViewCamera;
struct RmViewRecord;        // gsys_Env.h

// ---- Scene clocks (view/scene_clocks) ---------------------------------------

struct SceneClock {
    f32 period = 0.0f;  // +0x00
    f32 time = 0.0f;    // +0x04

    /// The time taken on by the step, inside the period
    void Advance(f32 step) {
        time += step;
        if (period > 0.0f && period <= time) {
            do {
                time -= period;
            } while (period <= time);
        }
    }
};
static_assert(sizeof(SceneClock) == 0x08);

namespace SceneClockFlag {
constexpr u32 kStopStep = 1u << 0;
constexpr s32 kStopStepOverrideBit = 5;
constexpr u32 kScaleSet = 1u << 13;
}  // namespace SceneClockFlag

constexpr s32 ResolutionUpdateGateBit = 1;
constexpr u32 TimeStopFlag = 1u << 0;

struct SceneClocks {
    u32 flags = 0;
    u32 flags3b18 = 0;
    f32 timeScale = 0.0f;
    f32 frameStep = 0.0f;
    SceneClock clocks[4] = {};
    f32 stepCopy35c0 = 0.0f;
    f32 stepCopyD10 = 0.0f;
    f32 stepCopy1b30 = 0.0f;
};

void InitSceneClocks(SceneClocks& clocks);
void SetDefaultSceneClockPeriods(SceneClocks& clocks);
bool SetSceneClockScale(SceneClocks& clocks, u8 gateByte, u32 pauseFlag);
void AdvanceSceneClocks(SceneClocks& clocks, f32 frameStep);

// ---- The views' uniform blocks (c3) and their member copies ----------------------------------------------------------

constexpr s32 ViewBlockPreviousMatricesMember = 4;
constexpr s32 ViewBlockClockMember = 3;
constexpr s32 ViewBlockViewIdMember = 14;
constexpr s32 ViewBlockFrameMember = 15;
constexpr s32 ViewBlockSlotWeightsMember = 16;
constexpr s32 ViewBlockSetupMember = 19;
constexpr s32 ViewBlockClusterMember = 21;
constexpr s32 ViewBlockDepthGridMember = 23;

/// A copy of members between two blocks (ubo_block_member_copy)
struct BlockMemberCopyArgs {
    static constexpr u32 CurrentCopy = 0xffffffffu;
    static constexpr s32 SourceElement = -1;

    s32 srcFirst = 0;
    s32 srcLast = 0;
    s32 dstFirst = 0;
    u32 srcCopy = CurrentCopy;
    s32 srcElement = 0;
    u32 dstCopy = CurrentCopy;         // CurrentCopy: the source's copy if it names one, else the destination's current one
    s32 dstElement = SourceElement;    // SourceElement: the source's element
};

struct GridOccluder;
struct DepthGridStaging;

// ---- The camera members of a view's context block (view_camera: ubo_view_camera_write) ----

constexpr s32 ViewBlockMatricesMember = 0;
constexpr s32 ViewBlockDepthMember = 1;
constexpr s32 ViewBlockViewFlagsMember = 18;
constexpr s32 ViewBlockFrustumMember = 22;
constexpr s32 ViewBlockUserDataMember = 24;

/// m0: this frame's matrices
struct ViewBlockMatrices {
    nn::util::MatrixRowMajor4x3f view;            // +0x00
    nn::util::MatrixRowMajor4x4f viewProjection;  // +0x30: projection x view
    nn::util::MatrixRowMajor4x4f projection;      // +0x70
    nn::util::MatrixRowMajor4x3f inverseView;     // +0xb0: identity when the view is singular
};
static_assert(sizeof(ViewBlockMatrices) == 0xe0);
static_assert(NN_OFFSETOF(ViewBlockMatrices, viewProjection) == 0x30);
static_assert(NN_OFFSETOF(ViewBlockMatrices, projection) == 0x70);
static_assert(NN_OFFSETOF(ViewBlockMatrices, inverseView) == 0xb0);

/// m1: the depth and projection scalars
struct ViewBlockDepth {
    f32 nearZ;                    // +0x00
    f32 farZ;                     // +0x04
    f32 nearOverFar;              // +0x08
    f32 oneMinusNearOverFar;      // +0x0c
    f32 invRange;                 // +0x10: 1 / (far - near), 1 when they are equal
    f32 nearOverRange;            // +0x14
    f32 aspect;                   // +0x18
    f32 invAspect;                // +0x1c
    f32 range;                    // +0x20
    f32 invOneMinusNearOverFar;   // +0x24
    f32 rangeSign;                // +0x28: -1, 0 once the global range flag is set
    f32 invTanHalfFovyX;          // +0x2c
    f32 tanHalfFovyX;             // +0x30
    f32 tanHalfFovy;              // +0x34
    f32 fovy;                     // +0x38
    f32 invTanHalfFovy;           // +0x3c
};
static_assert(sizeof(ViewBlockDepth) == 0x40);

/// m18's first words
struct ViewBlockViewFlags {
    u32 flags;        // +0x00: bit 0 a view of mask bits 0 / 2, bit 6 of bits 1 / 3, bits 1..5 the mask's bits 5..9
    f32 viewParam;    // +0x04
    u32 reserved[2];  // +0x08
};
static_assert(sizeof(ViewBlockViewFlags) == 0x10);

/// m14: which view and camera it is
struct ViewBlockViewId {
    u32 viewSlot;      // +0x00
    u32 cameraIndex;   // +0x04
};
static_assert(sizeof(ViewBlockViewId) == 0x8);

/// m19: what the render pipeline sets up for a view (values: meaning U)
struct ViewBlockSetup {
    static constexpr s32 ColorCount = 16;

    s32 values[4];                             // +0x000
    nn::util::MatrixRowMajor4x3f matrix;       // +0x010
    nn::util::Float4 colors[ColorCount];       // +0x040
    nn::util::Float4 unk140;                   // +0x140: 0, 0, 0, 1
    u32 setupFlags;                            // +0x150: the view's
    u32 unk154;                                // +0x154: 0
    nn::util::Float2 point;                    // +0x158
};
static_assert(sizeof(ViewBlockSetup) == 0x160);
static_assert(NN_OFFSETOF(ViewBlockSetup, setupFlags) == 0x150);

/// m22: the frustum as the depth reconstruction and the meshlet culling read it
struct ViewBlockFrustum {
    f32 nearZ;                           // +0x000
    f32 farZ;                            // +0x004
    f32 aspect;                          // +0x008
    f32 oneMinusNearOverFar;             // +0x00c
    nn::util::Float2 offset;             // +0x010
    f32 range;                           // +0x018
    f32 nearOverRange;                   // +0x01c
    f32 rangeOverFar;                    // +0x020
    f32 rangeOverNear;                   // +0x024
    f32 invRange;                        // +0x028
    f32 invOneMinusNearOverFar;          // +0x02c
    f32 tanHalfFovyX;                    // +0x030
    f32 tanHalfFovy;                     // +0x034
    f32 fovy;                            // +0x038
    f32 one;                             // +0x03c
    nn::util::MatrixRowMajor4x3f view;           // +0x040
    nn::util::MatrixRowMajor4x3f inverseView;    // +0x070
    nn::util::MatrixRowMajor4x4f projection;     // +0x0a0
    nn::util::MatrixRowMajor4x4f inverseProjection;  // +0x0e0
    nn::util::Float4 corners[8];         // +0x120: the near corners, then the far ones (w 0)
    nn::util::Float4 sidePlanes[4];      // +0x1a0
    f32 screenToViewScaleX;              // +0x1e0: -2 tanX
    f32 screenToViewScaleY;              // +0x1e4: 2 tan
    f32 screenToViewOffsetX;             // +0x1e8
    f32 screenToViewOffsetY;             // +0x1ec
    f32 heightRatio;                     // +0x1f0: 0.5625
    f32 invTanHalfFovyX;                 // +0x1f4
    f32 invTanHalfFovy;                  // +0x1f8
    f32 depthDirection;                  // +0x1fc: 1, -1 with the projection sign
    f32 depthFar;                        // +0x200: the far end of the depth (near with the projection sign)
    f32 depthRange;                      // +0x204
    f32 depthNear;                       // +0x208
    f32 depthFarOverRange;               // +0x20c
    f32 clipMin;                         // +0x210
    f32 clipMax;                         // +0x214
    u32 reserved218[2];                  // +0x218
    f32 nearTimesFar;                    // +0x220
};
static_assert(NN_OFFSETOF(ViewBlockFrustum, view) == 0x040);
static_assert(NN_OFFSETOF(ViewBlockFrustum, corners) == 0x120);
static_assert(NN_OFFSETOF(ViewBlockFrustum, sidePlanes) == 0x1a0);
static_assert(NN_OFFSETOF(ViewBlockFrustum, screenToViewScaleX) == 0x1e0);
static_assert(NN_OFFSETOF(ViewBlockFrustum, depthFar) == 0x200);
static_assert(NN_OFFSETOF(ViewBlockFrustum, nearTimesFar) == 0x220);

/// m24
struct ViewBlockUserData {
    u64 userData;   // +0x00: the view record's +0x470
    u64 reserved;   // +0x08: 0
};
static_assert(sizeof(ViewBlockUserData) == 0x10);

/// The members ubo_view_camera_write writes from a view's own record into its current copy: m0, m1, m18, m22 and m24.
/// pipelineViewMask: the pipeline's +0x5e0, masked by the view's plane flags; rangeFlagSet: the graphics system's range
/// flag (m1's range sign 0 instead of -1). m4 (last frame's m0), m21 (the light cluster) and m23 (the depth grid) are
/// written apart (CopyBlockMembers, WriteViewCameraDepthGrid)
void WriteViewCameraMembers(const RenderViewCamera& camera, u32 pipelineViewMask, bool rangeFlagSet);
/// The same with another view matrix, projection (m0) and depth range (m1); m22 is the camera's own frustum all the same
void WriteViewCameraMembers(const RenderViewCamera& camera, const nn::util::MatrixRowMajor4x3f& view,
                            const nn::util::MatrixRowMajor4x4f& projection, const sead::Frustum& depthFrustum,
                            u32 pipelineViewMask, bool rangeFlagSet);

/// Copies members srcFirst..srcLast of one block to another's members from dstFirst
void CopyBlockMembers(const agl::UniformBlock& src, const agl::UniformBlock& dst, const BlockMemberCopyArgs& args);
void WriteViewBlockClocks(const agl::UniformBlock& block, const SceneClocks& clocks, u32 frameCounter);
/// Copies the main view's clock phases into another view's block (gsys::RmViewRecord::WriteViewPool, ubo_view_camera_write).
/// UpdateViewPoolClocks takes view 0's record past the count; the main view itself is left alone.
void CopyViewClocks(const agl::UniformBlock& mainBlock, const agl::UniformBlock& viewBlock);
void UpdateViewPoolClocks(const RenderViewCamera* pCameras, s32 cameraCount, u32 view);
/// The inverse of an affine 3x4 by its cofactors; the identity when the determinant is 0
nn::util::MatrixRowMajor4x3f InverseAffine(const nn::util::MatrixRowMajor4x3f& v);
/// projection * view
nn::util::MatrixRowMajor4x4f CalcViewProjection(const nn::util::MatrixRowMajor4x3f& view,
                                                const nn::util::MatrixRowMajor4x4f& projection);

void WriteViewCameraDepthGrid(const agl::UniformBlock& block,
                              const GridOccluder* pOccluder,
                              const DepthGridStaging* pDepthGrid);

// ---- The main camera views (gsys_CameraViews.cpp; view_main_records_set) -------------------------------------------------------------------

/// The main camera's views of a pipeline: the first three
constexpr u32 kMainCameraViewCount = 3;

/// Sets camera view `index` (view 0 past the count) of the element's pipeline (view_camera_set): the view, the frustum
/// and the cull volume from a view matrix, a projection and the cull's camera matrix, and the word the view keeps.
void SetCameraView(RmViewRecord& element, u32 index, const nn::util::MatrixRowMajor4x3f& view,
                   sead::Projection& projection, const nn::util::MatrixRowMajor4x3f& cullView, const u64* pUserData);

/// Sets the pipeline's main camera views, once a frame: each view's matrix and projection are the attachment's when the
/// holder has one in use, else the holder's camera and projection (the defaults where it has none). The frustum of each
/// is the attachment's camera too, unless `cullWithMainCamera`. Then the light cluster's frame begins on view 0's
/// frustum.
void UpdateMainCameraViews(RmViewRecord& element, bool cullWithMainCamera, agl::ViewFrustumCluster& cluster,
                           const u64* pUserData);

// ---- View focus smoothing (shadow/view_focus_smooth) ------------------------

struct FocusView {
    f32 focus = 0.0f;                  // +0x00
    f32 direct = 0.0f;                 // +0x04
    f32 target = 0.0f;                 // +0x08
    f32 smoothed = 0.0f;               // +0x0c
    nn::util::Float3 focusPoint = {};  // +0x10
    nn::util::Float3 directPoint = {}; // +0x1c
};
static_assert(sizeof(FocusView) == 0x28);
static_assert(NN_OFFSETOF(FocusView, focusPoint) == 0x10);
static_assert(NN_OFFSETOF(FocusView, directPoint) == 0x1c);

enum class FocusMode : u8 {
    kDirect = 0,
    kSmoothed = 1,
};

/// The scene's shadow focus set (engine layout over the fields read): a focus record per view.
struct FocusSet {
    u8 reserved00[0x8] = {};       // +0x00
    u32 viewCount = 0;             // +0x08: an index at or past it takes view 0
    u8 reserved0C[0x4] = {};       // +0x0c
    FocusView* pViews = nullptr;   // +0x10
    f32 smoothing = 0.0f;          // +0x18: the per-step rate
    u8 reserved1C[0x4] = {};       // +0x1c
    FocusMode mode = FocusMode::kDirect;  // +0x20 (else the focus is kept)
    u8 flags = 0;                  // +0x21: bit 1: the owner's camera, never its attachment
};
static_assert(NN_OFFSETOF(FocusSet, viewCount) == 0x08);
static_assert(NN_OFFSETOF(FocusSet, pViews) == 0x10);
static_assert(NN_OFFSETOF(FocusSet, smoothing) == 0x18);
static_assert(NN_OFFSETOF(FocusSet, mode) == 0x20);
static_assert(NN_OFFSETOF(FocusSet, flags) == 0x21);

/// The shadow focus of a view (per frame): the smoothed focus eased toward its target by 1 - (1 - smoothing)^step,
/// the focus by the mode, and the points at the focus and the direct distance along the owner's view axis. Nothing
/// without the owner or its camera.
void SmoothViewFocus(FocusSet& set, u32 viewIndex, const agl::lyr::Layer* pOwner, f32 step);

}  // namespace gsys
