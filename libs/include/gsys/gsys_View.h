#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace agl {
struct ViewFrustumCluster;
}  // namespace agl

namespace sead {
struct CameraView;
class Projection;
}  // namespace sead

namespace gsys {

struct ShadowCameraHolder;    // gsys_SunShadow.h
struct SunShadowViewElement;  // gsys_SunShadow.h

// ---- Scene clocks (view/scene_clocks) ---------------------------------------

struct SceneClock {
    f32 period = 0.0f;  // +0x00
    f32 time = 0.0f;    // +0x04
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

// ---- View uniform block pool & member copies (view/view_pool, view_camera, view_camera_m23) ----

struct ViewBlockMemberEntry {
    u32 count = 0;          // +0x00
    u32 offset = 0;         // +0x04
    u16 elementWords = 0;   // +0x08
    u16 reserved0a = 0;     // +0x0a
};
static_assert(sizeof(ViewBlockMemberEntry) == 0x0c);
static_assert(NN_OFFSETOF(ViewBlockMemberEntry, offset) == 0x04);
static_assert(NN_OFFSETOF(ViewBlockMemberEntry, elementWords) == 0x08);

struct ViewBlockLayout {
    const ViewBlockMemberEntry* pEntries = nullptr;
};

constexpr u32 ViewBlockDefaultAlignment = 0x100u;
constexpr u8 ViewBlockCopyCountMask = 0x0fu;
constexpr u32 ViewBlockCurrentCopyShift = 4u;
constexpr u32 ViewBlockCurrentCopy = 0xffffffffu;
constexpr s32 ViewBlockSourceSubSlot = -1;
constexpr s32 ViewBlockClockMember = 3;
constexpr s32 ViewBlockFrameMember = 15;
constexpr s32 ViewBlockDepthGridMember = 23;
constexpr usize ViewBlockDepthGridBytes = 0x2420u;

struct ViewBlock {
    const ViewBlockLayout* pLayout = nullptr;
    u8* pCurrentCpu = nullptr;
    u8* pCpuBase = nullptr;
    u64 offset = 0;
    u32 copySize = 0;
    u16 copyStride = 1;
    u8 copyState = 0;  // low nibble: copy count, high nibble: current copy
    u32 alignment = ViewBlockDefaultAlignment;

    u32 GetCurrentCopy() const { return static_cast<u32>(copyState) >> ViewBlockCurrentCopyShift; }
    u32 GetAlignedCopySize() const {
        const u32 a = alignment != 0 ? alignment : ViewBlockDefaultAlignment;
        return (copySize + a - 1u) & ~(a - 1u);
    }
    u8* GetCopyAddress(u32 copy, s32 subSlot) const;
};

namespace SceneViewFlag {
constexpr u8 kWritten = 1u << 0;
}  // namespace SceneViewFlag

struct SceneView {
    ViewBlock block{};
    u8 flags = 0;
};

struct ViewArray {
    s32 count = 0;
    SceneView* pViews = nullptr;
};

struct BlockMemberCopyArgs {
    s32 srcFirst = 0;
    s32 srcLast = 0;
    s32 dstFirst = 0;
    s32 dstLast = 0;
    u32 srcCopy = ViewBlockCurrentCopy;
    s32 srcSub = 0;
    u32 dstCopy = ViewBlockCurrentCopy;
    s32 dstSub = ViewBlockSourceSubSlot;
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
/// written apart (CopyViewBlockMembers, WriteViewCameraDepthGrid)
void WriteViewCameraMembers(const ViewBlock& block, const sead::CameraView& view, u32 pipelineViewMask, bool rangeFlagSet);

void CopyViewBlockMembers(const ViewBlock& src, const ViewBlock& dst, const BlockMemberCopyArgs& args);
void WriteViewBlockClocks(const ViewBlock& block, const SceneClocks& clocks, u32 frameCounter);
void CopyViewPoolClockMember(const ViewArray& views, u32 viewIndex);
void CopyViewCameraClockMember(const ViewArray& views, s64 viewIndex);
void WriteViewCameraDepthGrid(const ViewBlock& block,
                              const GridOccluder* pOccluder,
                              const DepthGridStaging* pDepthGrid);

// ---- The main camera views (gsys_CameraViews.cpp; view_main_records_set) -------------------------------------------------------------------

/// The main camera's views of a pipeline: the first three
constexpr u32 kMainCameraViewCount = 3;

/// Sets camera view `index` (view 0 past the count) of the element's pipeline (view_camera_set): the view, the frustum
/// and the cull volume from a view matrix, a projection and the cull's camera matrix, and the word the view keeps.
void SetCameraView(SunShadowViewElement& element, u32 index, const nn::util::MatrixRowMajor4x3f& view,
                   sead::Projection& projection, const nn::util::MatrixRowMajor4x3f& cullView, const u64* pUserData);

/// Sets the pipeline's main camera views, once a frame: each view's matrix and projection are the attachment's when the
/// holder has one in use, else the holder's camera and projection (the defaults where it has none). The frustum of each
/// is the attachment's camera too, unless `cullWithMainCamera`. Then the light cluster's frame begins on view 0's
/// frustum.
void UpdateMainCameraViews(SunShadowViewElement& element, bool cullWithMainCamera, agl::ViewFrustumCluster& cluster,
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
    u8 mode = 0;                   // +0x20: FocusMode (else the focus is kept)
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
void SmoothViewFocus(FocusSet& set, u32 viewIndex, const ShadowCameraHolder* pOwner, f32 step);

}  // namespace gsys
