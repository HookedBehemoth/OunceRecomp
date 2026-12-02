#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_BoundBox.h"
#include "sead/sead_Projection.h"

namespace sead {

struct CullBox {
    nn::util::Float4 min = {};  // +0x00
    nn::util::Float4 max = {};  // +0x10
};
static_assert(sizeof(CullBox) == 0x20);
static_assert(NN_OFFSETOF(CullBox, min) == 0x00);
static_assert(NN_OFFSETOF(CullBox, max) == 0x10);

struct CullVolumePlane {
    nn::util::Float4 normal = {};  // +0x00
    f32 d = 0.0f;                  // +0x10
    u8 pad14[0x0c] = {};           // +0x14
};
static_assert(sizeof(CullVolumePlane) == 0x20);
static_assert(NN_OFFSETOF(CullVolumePlane, normal) == 0x00);
static_assert(NN_OFFSETOF(CullVolumePlane, d) == 0x10);

struct CameraWorldBounds {
    nn::util::Float4 planes[6] = {};  // +0x00
    BoundBox3f box = {};              // +0x60
};
static_assert(sizeof(CameraWorldBounds) == 0x78);
static_assert(NN_OFFSETOF(CameraWorldBounds, planes) == 0x00);
static_assert(NN_OFFSETOF(CameraWorldBounds, box) == 0x60);

/// A view frustum from a camera matrix and a projection: its corners and side planes in view space, its planes and
/// bounding box in world space.
struct Frustum {
    static constexpr nn::util::MatrixRowMajor4x3f kIdentity43 = {{{1.0f, 0.0f, 0.0f, 0.0f},
                                                                   {0.0f, 1.0f, 0.0f, 0.0f},
                                                                   {0.0f, 0.0f, 1.0f, 0.0f}}};
    static constexpr nn::util::MatrixRowMajor4x4f kIdentity44 = {{{1.0f, 0.0f, 0.0f, 0.0f},
                                                                   {0.0f, 1.0f, 0.0f, 0.0f},
                                                                   {0.0f, 0.0f, 1.0f, 0.0f},
                                                                   {0.0f, 0.0f, 0.0f, 1.0f}}};
    static constexpr f32 kBoxUndefMin = __builtin_bit_cast(f32, 0x7f7fffffu);
    static constexpr f32 kBoxUndefMax = __builtin_bit_cast(f32, 0xff7fffffu);

    static constexpr u8 Flag_Perspective = 1u << 0;     // the projection matrix's m[3][2] < -0.5
    static constexpr u8 Flag_ProjectionSign = 1u << 1;  // the matrix's depth term (m[2][3] perspective, else m[2][2]) > 0

    // The defaults are the engine constructor's (identity matrices, planes facing +x, near 1, far 1000, fovy pi / 4,
    // aspect 16 / 9, an undefined world box)
    u64 engineVtable = 0;                                  // +0x000: the engine object's; not used here
    nn::util::Float4 sidePlanes[4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f},
                                      {1.0f, 0.0f, 0.0f, 0.0f}};   // +0x008
    nn::util::Float3 nearCorners[4] = {};                  // +0x048
    nn::util::Float3 farCorners[4] = {};                   // +0x078
    nn::util::MatrixRowMajor4x3f view = kIdentity43;               // +0x0a8
    nn::util::MatrixRowMajor4x3f inverseView = kIdentity43;        // +0x0d8
    nn::util::MatrixRowMajor4x4f view44 = kIdentity44;             // +0x108
    nn::util::MatrixRowMajor4x4f projection = kIdentity44;         // +0x148
    nn::util::MatrixRowMajor4x4f inverseProjection = kIdentity44;  // +0x188
    f32 nearZ = 1.0f;                                      // +0x1c8
    f32 farZ = 1000.0f;                                    // +0x1cc
    f32 fovy = 0.785398185f;                               // +0x1d0
    f32 aspect = 1.77777779f;                              // +0x1d4
    f32 tanFovy = 1.0f;                                    // +0x1d8: orthographic: the near plane's height
    f32 tanHalfFovy = 1.0f;                                // +0x1dc
    f32 invTanHalfFovy = 1.0f;                             // +0x1e0
    f32 invDepthRange = 0.001001001f;                      // +0x1e4: 1 / (far - near), 1 when they are equal
    nn::util::Float2 offset = {};                          // +0x1e8
    nn::util::Float4 worldPlanes[6] = {{1.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f},
                                       {1.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f},
                                       {1.0f, 0.0f, 0.0f, 0.0f}};   // +0x1f0: (normal, d), the inside where n·p + d <= 0
    BoundBox3f worldBox = {{kBoxUndefMin, kBoxUndefMin, kBoxUndefMin},
                           {kBoxUndefMax, kBoxUndefMax, kBoxUndefMax}};   // +0x250
    u8 flags = 0;                                          // +0x268
    u8 depthRangeZeroToOne = 0;                            // +0x269: the matrix maps to a 0..1 depth range
    u8 pad26a[6] = {};                                     // +0x26a

    /// The frustum of the camera (a view matrix) and the projection; brings the projection's attributes and matrices up
    /// to date first.
    void Set(const nn::util::MatrixRowMajor4x3f& cameraView, Projection& proj, s32 globalDepthMode);
    /// The frustum of a projection matrix and its attributes, with `inverseView` as it is.
    void SetFromProjection(f32 nearVal, f32 farVal, f32 fovyVal, f32 aspectVal,
                           const nn::util::MatrixRowMajor4x4f& projMtx, const nn::util::Float2& offsetVal);
    /// The view matrix, its inverse and its 4x4 transpose.
    void SetView(const nn::util::MatrixRowMajor4x3f& cameraView);
    /// The frustum of the projection (its attributes and matrix brought up to date first), the view as it is.
    void SetProjection(Projection& proj, s32 globalDepthMode);
    /// The world box and planes from the view-space corners and side planes and the inverse view.
    void UpdateWorld();
    /// The corners as the inverse projection of the depth range's box (depthMode 0: -1..1, 1: 0..1, 2 and up: 0..0)
    /// and the side planes through them.
    void ComputeOrthoCorners(const nn::util::MatrixRowMajor4x4f& invProj, u32 depthMode);

    bool TestAabb(const BoundBox3f& box) const;
    bool TestAabb5(const BoundBox3f& box) const;
};
static_assert(sizeof(Frustum) == 0x270);
static_assert(NN_OFFSETOF(Frustum, sidePlanes) == 0x008);
static_assert(NN_OFFSETOF(Frustum, nearCorners) == 0x048);
static_assert(NN_OFFSETOF(Frustum, farCorners) == 0x078);
static_assert(NN_OFFSETOF(Frustum, view) == 0x0a8);
static_assert(NN_OFFSETOF(Frustum, inverseView) == 0x0d8);
static_assert(NN_OFFSETOF(Frustum, view44) == 0x108);
static_assert(NN_OFFSETOF(Frustum, projection) == 0x148);
static_assert(NN_OFFSETOF(Frustum, inverseProjection) == 0x188);
static_assert(NN_OFFSETOF(Frustum, nearZ) == 0x1c8);
static_assert(NN_OFFSETOF(Frustum, offset) == 0x1e8);
static_assert(NN_OFFSETOF(Frustum, worldPlanes) == 0x1f0);
static_assert(NN_OFFSETOF(Frustum, worldBox) == 0x250);
static_assert(NN_OFFSETOF(Frustum, flags) == 0x268);
static_assert(NN_OFFSETOF(Frustum, depthRangeZeroToOne) == 0x269);

struct CameraVolume {
    static constexpr u16 SkipFlag_Plane2 = 1u << 0;
    static constexpr u16 SkipFlag_Plane3 = 1u << 1;

    nn::util::Float4 min = {};          // +0x00
    nn::util::Float4 max = {};          // +0x10
    CullVolumePlane planes[6] = {};     // +0x20
    s32 planeCount = 0;                 // +0xe0
    u32 testBox = 0;                    // +0xe4

    void SetFromFrustum(const Frustum& frustum, u16 planeSkipFlags = 0);
    bool IsBoxOutside(const CullBox& box) const;
    bool TestAabb(const CullBox& box) const;
    bool TestAabb(const BoundBox3f& box) const;
};
static_assert(sizeof(CameraVolume) == 0xe8);
static_assert(NN_OFFSETOF(CameraVolume, min) == 0x00);
static_assert(NN_OFFSETOF(CameraVolume, max) == 0x10);
static_assert(NN_OFFSETOF(CameraVolume, planes) == 0x20);
static_assert(NN_OFFSETOF(CameraVolume, planeCount) == 0xe0);
static_assert(NN_OFFSETOF(CameraVolume, testBox) == 0xe4);

using CullVolume = CameraVolume;

struct CameraView {
    static constexpr u8 Flag_Written = 1u << 0;
    static constexpr u8 Flag_InverseFromFrustum = 1u << 1;
    static constexpr u8 Flag_ProjectionSign = 1u << 2;

    nn::util::MatrixRowMajor4x3f view = {};         // +0x000
    nn::util::MatrixRowMajor4x3f inverseView = {};  // +0x030
    Frustum frustum = {};                           // +0x060
    u8 reserved2d0[0x1c] = {};                      // +0x2d0: the light cluster (+0x2d8) and depth grid (+0x2e0)
    f32 viewParam = 0.0f;                           // +0x2ec: the c3 view flags' second word (2.0 in the captures)
    CameraVolume volume = {};                       // +0x2f0
    u8 reserved3d8[0x90] = {};                      // +0x3d8
    u16 planeFlags = 0;                             // +0x468
    u8 flags = 0;                                   // +0x46a
    u8 pad46b[5] = {};                              // +0x46b
    u64 userData = 0;                               // +0x470
    u8 pad478[8] = {};                              // +0x478
};
static_assert(sizeof(CameraView) == 0x480);
static_assert(NN_OFFSETOF(CameraView, view) == 0x000);
static_assert(NN_OFFSETOF(CameraView, inverseView) == 0x030);
static_assert(NN_OFFSETOF(CameraView, frustum) == 0x060);
static_assert(NN_OFFSETOF(CameraView, viewParam) == 0x2ec);
static_assert(NN_OFFSETOF(CameraView, volume) == 0x2f0);
static_assert(NN_OFFSETOF(CameraView, planeFlags) == 0x468);
static_assert(NN_OFFSETOF(CameraView, flags) == 0x46a);
static_assert(NN_OFFSETOF(CameraView, userData) == 0x470);

bool IsVolumePlaneOutside(const CullVolumePlane& plane, const CullBox& box);
bool TestCameraAabb(const CameraWorldBounds& bounds, const BoundBox3f& box);
bool TestCameraAabb5(const CameraWorldBounds& bounds, const BoundBox3f& box);
void UpdateCameraView(CameraView& viewRecord, const nn::util::MatrixRowMajor4x3f& cameraView, Projection& proj,
                      const nn::util::MatrixRowMajor4x3f& frustumCamera, u64 userData = 0, s32 globalDepthMode = 0);

}  // namespace sead
