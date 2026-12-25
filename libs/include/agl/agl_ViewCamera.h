#pragma once

#include "agl/agl_DrawContext.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Frustum.h"

namespace gsys {
struct DepthGridStaging;
struct GridOccluder;
}  // namespace gsys

namespace agl {
struct ViewFrustumCluster;

/// A view camera's view flags (its view block's flags word, ANDed with the pipeline's view mask; the volume leaves out
/// planes by bits 0 and 1)
enum class ViewCameraViewFlag : u16 {
    None = 0,
    Unk0 = 1u << 0,   // set for a new view's cameras 5..22
    Unk4 = 1u << 4,   // set for its cameras 0..9 (a job's context flag 0x100)
    Unk6 = 1u << 6,   // a new camera's
    HasDepthGrid = 1u << 8,   // the view reads a depth grid
};
NN_UTIL_ENUM_FLAGS(ViewCameraViewFlag)

/// A view camera's flags
enum class ViewCameraFlag : u8 {
    None = 0,
    Used = 1u << 0,                 // a draw reads the block (set at the frame's start by the draws; the block written then)
    InverseFromFrustum = 1u << 1,
    ProjectionSign = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(ViewCameraFlag)

/// A view's camera with the camera's uniform block
struct ViewCamera {
    using ViewFlag = ViewCameraViewFlag;
    using Flag = ViewCameraFlag;

    ViewCamera() {}

    nn::util::MatrixRowMajor4x3f viewMatrix = sead::Frustum::kIdentity43;    // +0x000
    nn::util::MatrixRowMajor4x3f inverseView = sead::Frustum::kIdentity43;   // +0x030
    sead::Frustum frustum;                              // +0x060: the cull cameras point at it
    const gsys::GridOccluder* pOccluder = nullptr;      // +0x2d0: null: the view block has no depth grid
    /// +0x2d8: the view's light cluster (the manager's cluster of the same index, set when the cluster parameters
    /// enable the clusters); WriteViewPool copies its header into the view block's cluster member
    ViewFrustumCluster* pCluster = nullptr;
    const gsys::DepthGridStaging* pDepthGrid = nullptr;   // +0x2e0: copied into the view block
    s32 occluderIndexThreshold = 0;                     // +0x2e8: three times the scene's occluderThreshold (0: none)
    f32 viewParam = 2.0f;                               // +0x2ec: the view flags member's second word
    union {
        sead::CameraVolume volume;                      // +0x2f0: a new camera leaves it as it was
    };
    u8 reserved3d8[8];
    UniformBlock viewBlock;                             // +0x3e0: the view's uniform block (c3)
    ViewFlag viewFlags = ViewFlag::None;                // +0x468
    Flag flags = Flag::None;                            // +0x46a
    u8 reserved46b;
    u32 id = 0xffffffffu;                               // +0x46c: a hash of the view's and the camera's addresses
    u64 userData;                                       // +0x470
    u8 reserved478[8];
};
static_assert(NN_OFFSETOF(ViewCamera, frustum) == 0x60);
static_assert(NN_OFFSETOF(ViewCamera, pCluster) == 0x2d8);
static_assert(NN_OFFSETOF(ViewCamera, viewParam) == 0x2ec);
static_assert(NN_OFFSETOF(ViewCamera, pOccluder) == 0x2d0);
static_assert(NN_OFFSETOF(ViewCamera, pDepthGrid) == 0x2e0);
static_assert(NN_OFFSETOF(ViewCamera, volume) == 0x2f0);
static_assert(NN_OFFSETOF(ViewCamera, viewBlock) == 0x3e0);
static_assert(NN_OFFSETOF(ViewCamera, userData) == 0x470);
static_assert(NN_OFFSETOF(ViewCamera, viewFlags) == 0x468);
static_assert(NN_OFFSETOF(ViewCamera, flags) == 0x46a);
static_assert(NN_OFFSETOF(ViewCamera, id) == 0x46c);
static_assert(sizeof(ViewCamera) == 0x480);

/// The camera's view, frustum, cull volume and flags from a view matrix, a projection and the cull's camera matrix
void UpdateViewCamera(ViewCamera& camera, const nn::util::MatrixRowMajor4x3f& viewMatrix, sead::Projection& projection,
                      const nn::util::MatrixRowMajor4x3f& frustumCamera, u64 userData = 0,
                      sead::DepthMode globalDepthMode = sead::DepthMode::kMinusOneToOne);

}  // namespace agl
