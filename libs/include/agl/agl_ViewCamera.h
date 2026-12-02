#pragma once

#include "agl/agl_DrawContext.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Frustum.h"

namespace gsys {
struct DepthGridStaging;
struct GridOccluder;
}  // namespace gsys

namespace agl {
struct ViewFrustumCluster;

/// A view's camera (its layout starts as sead::CameraView's) with the camera's uniform block
struct ViewCamera {
    static constexpr u16 Flag468_Unk0 = 1u << 0;        // set for a new view's cameras 5..22
    static constexpr u16 Flag468_Unk4 = 1u << 4;        // set for its cameras 0..9
    static constexpr u16 Flag468_Unk6 = 1u << 6;        // a new camera's
    static constexpr u8 Flag46a_Started = 1u << 0;      // set at the frame's start (meaning U)

    nn::util::MatrixRowMajor4x3f viewMatrix = sead::Frustum::kIdentity43;    // +0x000
    nn::util::MatrixRowMajor4x3f inverseView = sead::Frustum::kIdentity43;   // +0x030
    sead::Frustum frustum;                              // +0x060: the cull cameras point at it
    const gsys::GridOccluder* pOccluder = nullptr;      // +0x2d0: null: the view block has no depth grid
    /// +0x2d8: the view's light cluster (the manager's cluster of the same index, set when the cluster parameters
    /// enable the clusters); WriteViewPool copies its header into the view block's cluster member
    ViewFrustumCluster* pCluster = nullptr;
    const gsys::DepthGridStaging* pDepthGrid = nullptr;   // +0x2e0: copied into the view block
    u32 unk2e8 = 0;
    f32 viewParam = 2.0f;                               // +0x2ec: sead::CameraView's
    u8 reserved2f0[0x3e0 - 0x2f0];                      // (a new camera leaves it unset)
    UniformBlock viewBlock;                             // +0x3e0: the view's uniform block (c3)
    u16 flags468 = 0;                                   // +0x468: Flag468_*
    u8 flags46a = 0;                                    // +0x46a: Flag46a_*
    u8 reserved46b;
    u32 id = 0xffffffffu;                               // +0x46c: a hash of the view's and the camera's addresses
    u64 userData;                                       // +0x470: sead::CameraView's
    u8 reserved478[8];
};
static_assert(NN_OFFSETOF(ViewCamera, frustum) == 0x60);
static_assert(NN_OFFSETOF(ViewCamera, pCluster) == 0x2d8);
static_assert(NN_OFFSETOF(ViewCamera, viewParam) == 0x2ec);
static_assert(NN_OFFSETOF(ViewCamera, pOccluder) == 0x2d0);
static_assert(NN_OFFSETOF(ViewCamera, pDepthGrid) == 0x2e0);
static_assert(NN_OFFSETOF(ViewCamera, userData) == 0x470);
static_assert(NN_OFFSETOF(ViewCamera, viewBlock) == 0x3e0);
static_assert(NN_OFFSETOF(ViewCamera, flags468) == 0x468);
static_assert(NN_OFFSETOF(ViewCamera, flags46a) == 0x46a);
static_assert(NN_OFFSETOF(ViewCamera, id) == 0x46c);
static_assert(sizeof(ViewCamera) == 0x480);

}  // namespace agl
