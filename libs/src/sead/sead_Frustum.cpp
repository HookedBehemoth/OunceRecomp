#include "sead/sead_Frustum.h"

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
    nn::util::VectorSubtract(&e0, p0, p2);
    nn::util::VectorSubtract(&e1, p1, p2);
    nn::util::VectorCross(&n, e0, e1);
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

inline s32 SubWrap(s32 a, s32 b) {
    return static_cast<s32>(static_cast<u32>(a) - static_cast<u32>(b));
}

inline s32 MaxZero(s32 a) {
    return a < 0 ? 0 : a;
}

}  // namespace

void Frustum::ComputeOrthoCorners(const nn::util::MatrixRowMajor4x4f& invProj, u32 depthMode) {
    const f32 zNear = depthMode != 0 ? 0.0f : -1.0f;
    const f32 zFar = depthMode >= 2u ? 0.0f : 1.0f;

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

void Frustum::Set(const nn::util::MatrixRowMajor4x3f& cameraView, Projection& proj, s32 globalDepthMode) {
    view = cameraView;
    (void)nn::util::MatrixInverse(&inverseView, cameraView);

    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 3; ++c) {
            view44.m[r][c] = cameraView.m[c][r];
        }
        view44.m[r][3] = (r == 3) ? 1.0f : 0.0f;
    }

    proj.UpdateDerived();
    const nn::util::Float2 projOffset = proj.GetOffset();
    depthRangeZeroToOne = static_cast<u8>(proj.GetEffectiveDepthMode(globalDepthMode) & 0xff);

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
    flags = static_cast<u8>((flags & ~Flag_Perspective) | (isPerspective ? Flag_Perspective : 0u));

    const f32 depthTerm = isPerspective ? mCopy.m[2][3] : mCopy.m[2][2];
    flags = static_cast<u8>((flags & ~Flag_ProjectionSign) | (depthTerm > 0.0f ? Flag_ProjectionSign : 0u));

    const f32 depthScale = isPerspective ? (depthRange / (nearVal * farVal)) : depthRange;
    depthRangeZeroToOne = (nn::util::Abs(depthScale * depthTerm) <= 1.5f) ? 1 : 0;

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
        ComputeOrthoCorners(inverseProjection, depthRangeZeroToOne);
        invTanHalfFovy = 1.0f;
        const f32 height = nearCorners[1].y - nearCorners[0].y;
        tanFovy = height;
        tanHalfFovy = height;
    }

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

void UpdateCameraView(CameraView& viewRecord, const nn::util::MatrixRowMajor4x3f& cameraView, Projection& proj,
                      const nn::util::MatrixRowMajor4x3f& frustumCamera, u64 userData, s32 globalDepthMode) {
    viewRecord.view = cameraView;
    viewRecord.frustum.Set(frustumCamera, proj, globalDepthMode);
    viewRecord.userData = userData;

    bool same = true;
    for (s32 r = 0; r < 3 && same; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            if (!(viewRecord.view.m[r][c] == viewRecord.frustum.view.m[r][c])) {
                same = false;
                break;
            }
        }
    }

    u8 flags = viewRecord.flags;
    if (same) {
        viewRecord.inverseView = viewRecord.frustum.inverseView;
        flags = static_cast<u8>(flags | CameraView::Flag_InverseFromFrustum);
    } else {
        (void)nn::util::MatrixInverse(&viewRecord.inverseView, viewRecord.view);
        flags = static_cast<u8>(flags & ~CameraView::Flag_InverseFromFrustum);
    }

    if ((viewRecord.frustum.flags & Frustum::Flag_ProjectionSign) != 0) {
        flags = static_cast<u8>(flags | CameraView::Flag_ProjectionSign);
    } else {
        flags = static_cast<u8>(flags & ~CameraView::Flag_ProjectionSign);
    }
    viewRecord.flags = flags;

    viewRecord.volume.SetFromFrustum(viewRecord.frustum, viewRecord.planeFlags);
}

u32 TestOccluderSphere(const Occluder& occluder, const Sphere3f& viewSphere, f32 nearestDepth,
                       const OccluderRect& fallbackRect) {
    OccluderRect rect = fallbackRect;
    const f32 r = viewSphere.radius;

    if (occluder.projectionMode == OccluderProjectionMode::kPerspective) {
        const f32 z = viewSphere.center.z;
        const f32 farDepth = r - z;
        const f32 nearDepth = -z - r;
        const f32 depthFloor = occluder.depthFloor > nearDepth ? occluder.depthFloor : nearDepth;
        const f32 invFar = 1.0f / farDepth;
        const f32 invNear = 1.0f / depthFloor;

        const f32 xm = viewSphere.center.x - r;
        const f32 ym = viewSphere.center.y - r;
        const f32 xp = viewSphere.center.x + r;
        const f32 yp = viewSphere.center.y + r;

        const f32 xmax = Max2(invFar * xp, invNear * xp);
        const f32 ymax = Max2(invFar * yp, invNear * yp);
        const f32 xmin = Min2(invFar * xm, invNear * xm);
        const f32 ymin = Min2(invFar * ym, invNear * ym);

        const s32 ixMax = static_cast<s32>(xmax * occluder.projectionScale.x + occluder.projectionOffset.x);
        const s32 iyMax = static_cast<s32>(ymax * occluder.projectionScale.y + occluder.projectionOffset.y);
        const s32 ixMin = static_cast<s32>(xmin * occluder.projectionScale.x + occluder.projectionOffset.x);
        const s32 iyMin = static_cast<s32>(ymin * occluder.projectionScale.y + occluder.projectionOffset.y);

        const s32 h = static_cast<s32>(occluder.gridNyMinus1);
        const s32 w = static_cast<s32>(occluder.gridNxMinus1);
        rect.x0 = MaxZero(ixMin);
        rect.y0 = MaxZero(SubWrap(h, iyMax));
        rect.x1 = ixMax < w ? ixMax : w;
        const s32 y1 = SubWrap(h, iyMin);
        rect.y1 = y1 < h ? y1 : h;
    } else if (occluder.projectionMode == OccluderProjectionMode::kMode1) {
        if (occluder.pMode1Fn != nullptr) {
            occluder.pMode1Fn(occluder.pProjection, rect, viewSphere.center);
        }
    } else if (occluder.projectionMode == OccluderProjectionMode::kMode2) {
        if (occluder.pMode2Fn != nullptr) {
            const nn::util::Float3 radii = {r, r, r};
            occluder.pMode2Fn(occluder.pProjection, rect, viewSphere.center, radii);
        }
    }

    const u32 result = 1u & ~(occluder.flags >> Occluder::Flag_NoUndecidedBit);
    s32 level = static_cast<s32>(occluder.topLevel);
    if (level >= 0 && occluder.pLevels != nullptr && occluder.pPyramidCells != nullptr) {
        for (;;) {
            const u32 shift = static_cast<u32>(level + 1) & 31u;
            s32 cy = rect.y0 >> shift;
            const s32 cy1 = rect.y1 >> shift;
            if (cy > cy1) return result;
            const s32 cx = rect.x0 >> shift;
            const s32 cx1 = rect.x1 >> shift;
            if (cx > cx1) return result;

            const u32 li = static_cast<u32>(level) < occluder.levelCount ? static_cast<u32>(level) : 0u;
            const OccluderLevel& lvl = occluder.pLevels[li];
            const u32 stride = lvl.rowStride;
            u32 rowStart = static_cast<u32>(cy) * stride + static_cast<u32>(cx) + lvl.firstCell;
            const s32 width = cx1 - cx + 1;

            bool descend = false;
            for (;;) {
                u32 cellIdx = rowStart;
                for (s32 k = 0; k < width; ++k, ++cellIdx) {
                    const u32 ci = cellIdx < occluder.pyramidCellCount ? cellIdx : 0u;
                    const OccluderPyramidCell& cell = occluder.pPyramidCells[ci];
                    if (nearestDepth < cell.farDepth) return 0u;
                    if ((cell.undecided & 3u) != 0u || !(cell.nearDepth < nearestDepth)) {
                        descend = true;
                        break;
                    }
                }
                if (descend) break;
                rowStart += stride;
                if (cy == cy1) return result;
                ++cy;
            }

            if (level <= 0) break;
            --level;
        }
    }

    if (rect.y0 > rect.y1 || rect.x0 > rect.x1 || occluder.pDepthCells == nullptr) {
        return result;
    }

    const s64 stride = static_cast<s64>(occluder.depthRowStride);
    const OccluderDepthCell* pRow = occluder.pDepthCells + stride * static_cast<s64>(rect.y0) + static_cast<s64>(rect.x0);
    const s32 width = rect.x1 - rect.x0 + 1;
    u32 bits = 0u;

    for (s32 y = rect.y0; y <= rect.y1; ++y) {
        const OccluderDepthCell* pCell = pRow;
        for (s32 k = 0; k < width; ++k, ++pCell) {
            if (nearestDepth < pCell->farDepth) return 0u;
            bits |= pCell->bits;
        }
        pRow += stride;
    }

    return result | ((bits & 3u) << 1);
}

}  // namespace sead
