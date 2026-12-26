#include "sead/sead_Frustum.h"

#include "agl/agl_OcclusionDepth.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Matrix.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_Vector.h"

namespace sead {

namespace {

inline nn::util::Float4 MakeSidePlane(const nn::util::Float3& p0, const nn::util::Float3& p1,
                                      const nn::util::Float3& p2) {
    nn::util::Float3 e0 = {};
    nn::util::Float3 e1 = {};
    nn::util::Float3 n = {};
    e0 = nn::util::VectorSubtract(p0, p2);
    e1 = nn::util::VectorSubtract(p1, p2);
    n = nn::util::VectorCross(e0, e1);
    nn::util::VectorNormalize(&n, n);
    const f32 d = nn::util::VectorDot(n, p0);
    return {n.x, n.y, n.z, d};
}

inline nn::util::Float3 UnprojectCorner(const nn::util::MatrixRowMajor4x4f& invProj, f32 x, f32 y, f32 z) {
    const f32 rx = invProj.m[0][0] * x + invProj.m[0][1] * y + invProj.m[0][2] * z + invProj.m[0][3];
    const f32 ry = invProj.m[1][0] * x + invProj.m[1][1] * y + invProj.m[1][2] * z + invProj.m[1][3];
    const f32 rz = invProj.m[2][0] * x + invProj.m[2][1] * y + invProj.m[2][2] * z + invProj.m[2][3];
    const f32 rw = invProj.m[3][0] * x + invProj.m[3][1] * y + invProj.m[3][2] * z + invProj.m[3][3];
    const f32 invW = 1.0f / rw;
    return {rx * invW, ry * invW, rz * invW};
}

inline nn::util::Float3 TransformPoint(const nn::util::MatrixRowMajor4x3f& m, const nn::util::Float3& p) {
    return {
        m.m[0][0] * p.x + m.m[0][1] * p.y + m.m[0][2] * p.z + m.m[0][3],
        m.m[1][0] * p.x + m.m[1][1] * p.y + m.m[1][2] * p.z + m.m[1][3],
        m.m[2][0] * p.x + m.m[2][1] * p.y + m.m[2][2] * p.z + m.m[2][3],
    };
}

inline nn::util::Float3 TransformDirection(const nn::util::MatrixRowMajor4x3f& m, const nn::util::Float3& v) {
    return {
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z,
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z,
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z,
    };
}

inline f32 Min2(f32 a, f32 b) {
    if (a != a) return a;
    if (b != b) return b;
    return a < b ? a : b;
}

inline f32 Max2(f32 a, f32 b) {
    if (a != a) return a;
    if (b != b) return b;
    return a > b ? a : b;
}

inline f32 Min4(f32 a, f32 b, f32 c, f32 d) {
    return Min2(Min2(a, b), Min2(c, d));
}

inline f32 Max4(f32 a, f32 b, f32 c, f32 d) {
    return Max2(Max2(a, b), Max2(c, d));
}

inline f32 PlaneCornerEval(const nn::util::Float4& plane, const BoundBox3f& box) {
    const f32 sx = plane.x < 0.0f ? box.max.x : box.min.x;
    const f32 sy = plane.y < 0.0f ? box.max.y : box.min.y;
    const f32 sz = plane.z < 0.0f ? box.max.z : box.min.z;
    return plane.w + (plane.x * sx + plane.y * sy + plane.z * sz);
}

}  // namespace

void Frustum::ConstructOfGame(u8 depthRange) {
    engineVtable = reinterpret_cast<u64>(engine::pFrustumVirtuals);
    for (nn::util::Float4& plane : sidePlanes) plane = {1.0f, 0.0f, 0.0f, 0.0f};
    for (nn::util::Float3& corner : nearCorners) corner = {0.0f, 0.0f, 0.0f};
    for (nn::util::Float3& corner : farCorners) corner = {0.0f, 0.0f, 0.0f};
    view = kIdentity43;
    inverseView = kIdentity43;
    view44 = kIdentity44;
    projection = kIdentity44;
    inverseProjection = kIdentity44;
    nearZ = 1.0f;
    farZ = 1000.0f;
    fovy = 0.785398185f;
    aspect = 1.77777779f;
    tanFovy = 1.0f;
    tanHalfFovy = 1.0f;
    invTanHalfFovy = 1.0f;
    invDepthRange = 0.001001001f;
    offset = {0.0f, 0.0f};
    for (nn::util::Float4& plane : worldPlanes) plane = {1.0f, 0.0f, 0.0f, 0.0f};
    worldBox = {{kBoxUndefMin, kBoxUndefMin, kBoxUndefMin}, {kBoxUndefMax, kBoxUndefMax, kBoxUndefMax}};
    flags = FrustumFlag::None;
    depthRangeZeroToOne = depthRange;
}

void Frustum::ComputeOrthoCorners(const nn::util::MatrixRowMajor4x4f& invProj, DepthMode depthMode) {
    const f32 zNear = depthMode != DepthMode::kMinusOneToOne ? 0.0f : -1.0f;
    const f32 zFar = static_cast<u32>(depthMode) >= 2u ? 0.0f : 1.0f;

    nearCorners[0] = UnprojectCorner(invProj, -1.0f, -1.0f, zNear);
    nearCorners[1] = UnprojectCorner(invProj, -1.0f, 1.0f, zNear);
    nearCorners[2] = UnprojectCorner(invProj, 1.0f, 1.0f, zNear);
    nearCorners[3] = UnprojectCorner(invProj, 1.0f, -1.0f, zNear);

    farCorners[0] = UnprojectCorner(invProj, -1.0f, -1.0f, zFar);
    farCorners[1] = UnprojectCorner(invProj, -1.0f, 1.0f, zFar);
    farCorners[2] = UnprojectCorner(invProj, 1.0f, 1.0f, zFar);
    farCorners[3] = UnprojectCorner(invProj, 1.0f, -1.0f, zFar);

    sidePlanes[0] = MakeSidePlane(nearCorners[0], nearCorners[1], farCorners[0]);
    sidePlanes[1] = MakeSidePlane(nearCorners[2], nearCorners[3], farCorners[2]);
    sidePlanes[2] = MakeSidePlane(nearCorners[1], nearCorners[2], farCorners[1]);
    sidePlanes[3] = MakeSidePlane(nearCorners[3], nearCorners[0], farCorners[3]);
}

void Frustum::Set(const nn::util::MatrixRowMajor4x3f& cameraView, ProjectionRoot& proj) {
    SetView(cameraView);
    SetProjection(proj);
}

void Frustum::SetProjection(ProjectionRoot& proj) {
    void* pDirect = proj.Cast(engine::MakeTypeObject(engine::pDirectProjectionType, engine::pPerspectiveTypeVtable));
    if (pDirect != nullptr) {
        static_cast<DirectProjection*>(pDirect)->DirectProjection::UpdateAttributesForDirectProjection(agl::GetGraphicsDepthMode());
    }
    nn::util::Float2 projOffset;
    proj.GetOffset(&projOffset);
    const nn::util::MatrixRowMajor4x4f& matrix = proj.GetProjectionMatrix();
    const f32 n = proj.GetNear();
    const f32 f = proj.GetFar();
    const f32 fov = proj.GetFovy();
    SetFromProjection(n, f, fov, proj.GetAspect(), matrix, projOffset);
}

void Frustum::SetView(const nn::util::MatrixRowMajor4x3f& cameraView) {
    view = cameraView;
    (void)nn::util::MatrixInverse(&inverseView, cameraView);

    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 3; ++c) {
            view44.m[r][c] = cameraView.m[c][r];
        }
        view44.m[r][3] = (r == 3) ? 1.0f : 0.0f;
    }
}

void Frustum::SetProjection(Projection& proj, DepthMode globalDepthMode) {
    proj.UpdateAttributesForDirectProjection(globalDepthMode);
    const nn::util::Float2 projOffset = proj.GetOffset();
    const nn::util::MatrixRowMajor4x4f& projMtx = proj.GetProjectionMatrix(globalDepthMode);
    const f32 n = proj.GetNear();
    const f32 f = proj.GetFar();
    const f32 fov = proj.GetFovy();
    const f32 asp = proj.GetAspect();

    SetFromProjection(n, f, fov, asp, projMtx, projOffset);
}

void Frustum::SetFromProjection(f32 nearVal, f32 farVal, f32 fovyVal, f32 aspectVal,
                                const nn::util::MatrixRowMajor4x4f& projMtx, const nn::util::Float2& offsetVal) {
    const nn::util::MatrixRowMajor4x4f mCopy = projMtx;
    const nn::util::Float2 offCopy = offsetVal;

    projection = mCopy;
    nearZ = nearVal;
    farZ = farVal;
    fovy = fovyVal;
    aspect = aspectVal;
    offset = offCopy;

    const f32 depthRange = farVal - nearVal;
    invDepthRange = (farVal == nearVal) ? 1.0f : (1.0f / depthRange);

    const bool isPerspective = mCopy.m[3][2] < -0.5f;
    flags = (flags & ~FrustumFlag::Perspective) | (isPerspective ? FrustumFlag::Perspective : FrustumFlag::None);

    const f32 depthTerm = isPerspective ? mCopy.m[2][3] : mCopy.m[2][2];
    flags = (flags & ~FrustumFlag::ProjectionSign) | (depthTerm > 0.0f ? FrustumFlag::ProjectionSign : FrustumFlag::None);

    const f32 depthScale = isPerspective ? (depthRange / (nearVal * farVal)) : depthRange;
    depthRangeZeroToOne = !(nn::util::Abs(depthScale * depthTerm) > 1.5f) ? 1 : 0;

    (void)nn::util::MatrixInverse(&inverseProjection, mCopy);

    if (isPerspective) {
        tanFovy = nn::util::Tan(fovyVal);
        tanHalfFovy = nn::util::Tan(fovyVal * 0.5f);
        invTanHalfFovy = 1.0f / tanHalfFovy;

        const f32 leftScale = 1.0f - 2.0f * offset.x;
        const f32 rightScale = 1.0f + 2.0f * offset.x;
        const f32 bottomScale = 1.0f - 2.0f * offset.y;
        const f32 topScale = 1.0f + 2.0f * offset.y;

        const f32 bottomTan = -tanHalfFovy * bottomScale;
        const f32 topTan = tanHalfFovy * topScale;
        const f32 leftTan = -(tanHalfFovy * aspectVal) * leftScale;
        const f32 rightTan = (tanHalfFovy * aspectVal) * rightScale;

        nearCorners[0] = {nearVal * leftTan, nearVal * bottomTan, -nearVal};
        nearCorners[1] = {nearVal * leftTan, nearVal * topTan, -nearVal};
        nearCorners[2] = {nearVal * rightTan, nearVal * topTan, -nearVal};
        nearCorners[3] = {nearVal * rightTan, nearVal * bottomTan, -nearVal};

        farCorners[0] = {farVal * leftTan, farVal * bottomTan, -farVal};
        farCorners[1] = {farVal * leftTan, farVal * topTan, -farVal};
        farCorners[2] = {farVal * rightTan, farVal * topTan, -farVal};
        farCorners[3] = {farVal * rightTan, farVal * bottomTan, -farVal};

        sidePlanes[0] = MakeSidePlane(nearCorners[0], nearCorners[1], farCorners[0]);
        sidePlanes[1] = MakeSidePlane(nearCorners[2], nearCorners[3], farCorners[2]);
        sidePlanes[2] = MakeSidePlane(nearCorners[1], nearCorners[2], farCorners[1]);
        sidePlanes[3] = MakeSidePlane(nearCorners[3], nearCorners[0], farCorners[3]);
    } else {
        ComputeOrthoCorners(inverseProjection, depthRangeZeroToOne ? DepthMode::kZeroToOne : DepthMode::kMinusOneToOne);
        invTanHalfFovy = 1.0f;
        const f32 height = nearCorners[1].y - nearCorners[0].y;
        tanFovy = height;
        tanHalfFovy = height;
    }

    UpdateWorld();
}

void Frustum::UpdateWorld() {
    worldBox.SetUndef();
    nn::util::Float3 worldCorners[8] = {};
    for (s32 i = 0; i < 8; ++i) {
        const nn::util::Float3& c = i < 4 ? nearCorners[i] : farCorners[i - 4];
        worldCorners[i] = TransformPoint(inverseView, c);
        worldBox.Extend(worldCorners[i]);
    }

    const nn::util::Float3 viewNormals[6] = {
        {sidePlanes[0].x, sidePlanes[0].y, sidePlanes[0].z},
        {sidePlanes[1].x, sidePlanes[1].y, sidePlanes[1].z},
        {0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, -1.0f},
        {sidePlanes[2].x, sidePlanes[2].y, sidePlanes[2].z},
        {sidePlanes[3].x, sidePlanes[3].y, sidePlanes[3].z},
    };
    constexpr s32 kAnchorCorners[6] = {0, 2, 0, 4, 1, 3};
    constexpr f32 kUnitTolerance = __builtin_bit_cast(f32, 0x38d1b717u);

    for (s32 i = 0; i < 6; ++i) {
        nn::util::Float3 wn = TransformDirection(inverseView, viewNormals[i]);
        nn::util::VectorNormalize(&wn, wn);
        const f32 len = nn::util::Sqrt(wn.x * wn.x + wn.y * wn.y + wn.z * wn.z);
        if (!(nn::util::Abs(len - 1.0f) <= kUnitTolerance)) {
            wn = {0.0f, 0.0f, 1.0f};
        }
        const f32 d = -nn::util::VectorDot(wn, worldCorners[kAnchorCorners[i]]);
        worldPlanes[i] = {wn.x, wn.y, wn.z, d};
    }
}

bool Frustum::TestAabb(const BoundBox3f& box) const {
    CameraWorldBounds bounds = {};
    nn::util::CopyMemory(bounds.planes, worldPlanes, sizeof(bounds.planes));
    bounds.box = worldBox;
    return TestCameraAabb(bounds, box);
}

bool Frustum::TestAabb5(const BoundBox3f& box) const {
    CameraWorldBounds bounds = {};
    nn::util::CopyMemory(bounds.planes, worldPlanes, sizeof(bounds.planes));
    bounds.box = worldBox;
    return TestCameraAabb5(bounds, box);
}

void CameraVolume::SetFromFrustum(const Frustum& frustum, u16 planeSkipFlags) {
    auto storePlane = [&](s32 dstIdx, const nn::util::Float4& wp) {
        planes[dstIdx].normal = {wp.x, wp.y, wp.z, 0.0f};
        planes[dstIdx].d = wp.w;
    };

    s32 count = 0;
    storePlane(count++, frustum.worldPlanes[0]);
    storePlane(count++, frustum.worldPlanes[1]);
    if ((planeSkipFlags & SkipFlag_Plane2) == 0) {
        storePlane(count++, frustum.worldPlanes[2]);
    }
    if ((planeSkipFlags & SkipFlag_Plane3) == 0) {
        storePlane(count++, frustum.worldPlanes[3]);
    }
    storePlane(count++, frustum.worldPlanes[4]);
    storePlane(count++, frustum.worldPlanes[5]);

    planeCount = count;
    testBox = 0;
    min = {frustum.worldBox.min.x, frustum.worldBox.min.y, frustum.worldBox.min.z, 0.0f};
    max = {frustum.worldBox.max.x, frustum.worldBox.max.y, frustum.worldBox.max.z, 0.0f};
}

bool CameraVolume::IsBoxOutside(const CullBox& box) const {
    if (min.x > box.max.x || min.y > box.max.y || min.z > box.max.z || min.w > box.max.w) return true;
    if (box.min.x > max.x || box.min.y > max.y || box.min.z > max.z || box.min.w > max.w) return true;
    return false;
}

bool IsVolumePlaneOutside(const CullVolumePlane& plane, const CullBox& box) {
    const f32 qx = plane.normal.x >= 0.0f ? box.min.x : box.max.x;
    const f32 qy = plane.normal.y >= 0.0f ? box.min.y : box.max.y;
    const f32 qz = plane.normal.z >= 0.0f ? box.min.z : box.max.z;
    const f32 qw = plane.normal.w >= 0.0f ? box.min.w : box.max.w;

    const f32 m0 = plane.normal.x * qx;
    const f32 m1 = plane.normal.y * qy;
    const f32 m2 = plane.normal.z * qz;
    const f32 m3 = plane.normal.w * qw;

    const f32 s = ((m2 + m0) + (m3 + m1)) + plane.d;
    return s > 0.0f;
}

bool CameraVolume::TestAabb(const CullBox& box) const {
    if (testBox != 0 && IsBoxOutside(box)) return false;
    if (planeCount < 1) return true;
    for (s32 k = 0; k < planeCount; ++k) {
        if (IsVolumePlaneOutside(planes[k], box)) return false;
    }
    return true;
}

bool CameraVolume::TestAabb(const BoundBox3f& box) const {
    const CullBox cullBox = {
        {box.min.x, box.min.y, box.min.z, 0.0f},
        {box.max.x, box.max.y, box.max.z, 0.0f},
    };
    return TestAabb(cullBox);
}

bool TestCameraAabb(const CameraWorldBounds& bounds, const BoundBox3f& box) {
    if (Min4(bounds.box.max.x - box.min.x, bounds.box.max.y - box.min.y, bounds.box.max.z - box.min.z, 0.0f) < 0.0f) {
        return false;
    }
    if (Min4(box.max.x - bounds.box.min.x, box.max.y - bounds.box.min.y, box.max.z - bounds.box.min.z, 0.0f) < 0.0f) {
        return false;
    }
    const f32 e0 = PlaneCornerEval(bounds.planes[0], box);
    const f32 e1 = PlaneCornerEval(bounds.planes[1], box);
    const f32 e2 = PlaneCornerEval(bounds.planes[2], box);
    const f32 e3 = PlaneCornerEval(bounds.planes[3], box);
    if (Max4(e0, e1, e2, e3) > 0.0f) return false;

    const f32 e4 = PlaneCornerEval(bounds.planes[4], box);
    const f32 e5 = PlaneCornerEval(bounds.planes[5], box);
    if (Max2(e4, e5) > 0.0f) return false;

    return true;
}

bool TestCameraAabb5(const CameraWorldBounds& bounds, const BoundBox3f& box) {
    if (Min4(bounds.box.max.x - box.min.x, bounds.box.max.y - box.min.y, bounds.box.max.z - box.min.z, 0.0f) < 0.0f) {
        return false;
    }
    if (Min4(box.max.x - bounds.box.min.x, box.max.y - bounds.box.min.y, box.max.z - bounds.box.min.z, 0.0f) < 0.0f) {
        return false;
    }
    const f32 e0 = PlaneCornerEval(bounds.planes[0], box);
    const f32 e1 = PlaneCornerEval(bounds.planes[1], box);
    const f32 e2 = PlaneCornerEval(bounds.planes[2], box);
    if (Max4(e0, e1, e2, 0.0f) > 0.0f) return false;

    const f32 e4 = PlaneCornerEval(bounds.planes[4], box);
    const f32 e5 = PlaneCornerEval(bounds.planes[5], box);
    if (Max2(e4, e5) > 0.0f) return false;

    return true;
}

}  // namespace sead
