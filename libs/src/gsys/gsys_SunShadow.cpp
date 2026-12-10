#include "gsys/gsys_Env.h"
#include "agl/agl_OcclusionDepth.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_Math.h"

#include <cfloat>

#include "nn/util/util_Matrix.h"
#include "nn/util/util_Vector.h"

namespace gsys {

namespace {

f32 DistanceSquared(const nn::util::Float3& a, const nn::util::Float3& b) {
    const f32 dx = a.x - b.x;
    const f32 dy = a.y - b.y;
    const f32 dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

nn::util::Float3 Transform(const nn::util::MatrixRowMajor4x3f& m, const nn::util::Float3& v) {
    return {
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z + m.m[0][3],
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z + m.m[1][3],
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z + m.m[2][3],
    };
}

void AddFace(ShadowBody& body, s32 c0, s32 c1, s32 c2, s32 c3) {
    ShadowBodyPolygon* pFace = body.OtherList().PushNew();
    pFace->PushBack(body.corners[c0]);
    pFace->PushBack(body.corners[c1]);
    pFace->PushBack(body.corners[c2]);
    pFace->PushBack(body.corners[c3]);
}

/// The up of the type-2 light basis
constexpr nn::util::Float3 kShadowUp = {0.0f, 0.0f, 1.0f};
/// The texel grid the fits of the setup and the refit pass (type 1 never reads it)
constexpr s32 kTexelGridOne[2] = {1, 1};

void BuildBoxCorners(nn::util::Float3 corners[8], const ShadowBox& b) {
    corners[0] = {b.min.x, b.min.y, b.min.z};
    corners[1] = {b.max.x, b.min.y, b.min.z};
    corners[2] = {b.max.x, b.min.y, b.max.z};
    corners[3] = {b.min.x, b.min.y, b.max.z};
    corners[4] = {b.min.x, b.max.y, b.min.z};
    corners[5] = {b.max.x, b.max.y, b.min.z};
    corners[6] = {b.max.x, b.max.y, b.max.z};
    corners[7] = {b.min.x, b.max.y, b.max.z};
}

constexpr nn::util::MatrixRowMajor4x3f kIdentity = {{
    {1.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, 1.0f, 0.0f},
}};

/// The unit vector opposite to a view's z row (its forward)
nn::util::Float3 ViewForward(const nn::util::MatrixRowMajor4x3f& view) {
    nn::util::Float3 forward = {-view.m[2][0], -view.m[2][1], -view.m[2][2]};
    nn::util::VectorNormalize(&forward, forward);
    return forward;
}

/// The eye of a view: -(R^T t)
nn::util::Float3 ViewEye(const nn::util::MatrixRowMajor4x3f& view) {
    const auto& m = view.m;
    return {
        -(m[0][0] * m[0][3] + m[1][0] * m[1][3] + m[2][0] * m[2][3]),
        -(m[0][1] * m[0][3] + m[1][1] * m[1][3] + m[2][1] * m[2][3]),
        -(m[0][2] * m[0][3] + m[1][2] * m[1][3] + m[2][2] * m[2][3]),
    };
}

/// up, or a world axis when it is parallel to dir: y for a mostly horizontal dir, else z
nn::util::Float3 ChooseUp(const nn::util::Float3& dir, const nn::util::Float3& up) {
    nn::util::Float3 side = {};
    nn::util::VectorCross(&side, dir, up);
    if (nn::util::math::sqrt(nn::util::VectorDot(side, side)) < FLT_EPSILON) {
        if (nn::util::math::sqrt(dir.x * dir.x + dir.z * dir.z) > nn::util::math::fabs(dir.y)) return {0.0f, 1.0f, 0.0f};
        return {0.0f, 0.0f, 1.0f};
    }
    return up;
}

/// LookAt from eye to at; the view stays the identity when they are equal
void LookAt(nn::util::MatrixRowMajor4x3f* pOutView,
            const nn::util::Float3& eye,
            const nn::util::Float3& at,
            const nn::util::Float3& up) {
    nn::util::Float3 unitUp = {};
    nn::util::VectorNormalize(&unitUp, up);
    nn::util::MatrixRowMajor4x3f view = kIdentity;
    nn::util::MatrixLookAtRightHanded(&view, eye, at, unitUp);
    *pOutView = view;
}

/// The corners of a face of the NDC box (a, b, c, d): the plane is (c - a) x (b - a)
struct PlaneFace {
    s32 a, b, c, d;
};
constexpr PlaneFace kPlaneFaces[6] = {
    {3, 7, 6, 2}, {1, 5, 4, 0}, {0, 4, 7, 3}, {2, 6, 5, 1}, {7, 4, 5, 6}, {2, 1, 0, 3},
};
constexpr f32 kPlaneUnitTolerance = FLT_EPSILON * 10.0f;
constexpr f32 kPlaneLightFacing = -0.001f;

/// Plane i; an index past the array is plane 0
f32* PlaneAt(ShadowCascadePlanes& planes, s32 i) {
    return planes.planes[static_cast<u32>(i) < static_cast<u32>(MaxCascadePlanes) ? i : 0];
}

void SetPlane(f32* plane, const nn::util::Float3& n, f32 d) {
    plane[0] = n.x;
    plane[1] = n.y;
    plane[2] = n.z;
    plane[3] = d;
}

bool IsUnit(const nn::util::Float3& n) {
    return nn::util::math::fabs(nn::util::VectorDot(n, n) - 1.0f) <= kPlaneUnitTolerance;
}

/// A plane with this normal raises its d to d; false when there is none
bool MergePlane(ShadowCascadePlanes& planes, const nn::util::Float3& n, f32 d) {
    for (s32 k = 0; k < planes.planeCount; ++k) {
        f32* plane = PlaneAt(planes, k);
        if (nn::util::math::fabs(n.x * plane[0] + n.y * plane[1] + n.z * plane[2] - 1.0f) <= kPlaneUnitTolerance) {
            plane[3] = d > plane[3] ? d : plane[3];
            return true;
        }
    }
    return false;
}

/// The candidate plane is written to the slot past the last; it is counted in unless merged
void AddPlane(ShadowCascadePlanes& planes, const nn::util::Float3& n, f32 d) {
    if (!MergePlane(planes, n, d)) {
        SetPlane(PlaneAt(planes, planes.planeCount), n, d);
        planes.planeCount++;
    }
}

// ---- the light's fit

constexpr nn::util::Float3 kAxisX = {1.0f, 0.0f, 0.0f};
constexpr nn::util::Float3 kAxisZ = {0.0f, 0.0f, 1.0f};
/// The up is taken as parallel to the light past this cosine
constexpr f32 kParallelCosine = 0.9999999f;
/// The light's projection: the identity looking down -z
constexpr nn::util::MatrixRowMajor4x4f kLookDownZ = {{
    {1.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, -1.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 1.0f},
}};

// ---- the splits

/// The fovy ratios from the camera's tan(fovy / 2)
constexpr f32 kFovyRatioBase = -0.230951f;
constexpr f32 kFovyRatioScale = 2.639783f;
constexpr f32 kLowResRatioBase = -1.350833f;
constexpr f32 kLowResRatioScale = 5.041378f;

/// x clamped to 0..1 (NaN stays)
f32 Clamp01(f32 x) {
    const f32 upper = x > 1.0f ? 1.0f : x;
    return x < 0.0f ? 0.0f : upper;
}

// ---- the caster fit

bool IsEmpty(const ShadowBox& box) {
    return box.min.x > box.max.x || box.min.y > box.max.y || box.min.z > box.max.z;
}

void Merge(ShadowBox* pBox, const ShadowBox& box) {
    if (pBox->min.x > box.min.x) pBox->min.x = box.min.x;
    if (pBox->min.y > box.min.y) pBox->min.y = box.min.y;
    if (pBox->min.z > box.min.z) pBox->min.z = box.min.z;
    if (pBox->max.x < box.max.x) pBox->max.x = box.max.x;
    if (pBox->max.y < box.max.y) pBox->max.y = box.max.y;
    if (pBox->max.z < box.max.z) pBox->max.z = box.max.z;
}

/// The faces of a box by its corners (BuildBoxCorners' order): the plane is (c - a) x (b - a)
struct BoxFace {
    s32 a, b, c;
};
constexpr BoxFace kBoxFaces[6] = {{0, 1, 5}, {3, 7, 6}, {0, 3, 2}, {5, 6, 7}, {4, 7, 3}, {1, 2, 6}};

/// Clip space to shadow texture space: x and y from -1..1 to 0..1 (y flipped), z from -1..1 or kept (0..1)
constexpr nn::util::MatrixRowMajor4x4f kTextureBiasMinusOneToOne = {{
    {0.5f, 0.0f, 0.0f, 0.5f},
    {0.0f, -0.5f, 0.0f, 0.5f},
    {0.0f, 0.0f, 0.5f, 0.5f},
    {0.0f, 0.0f, 0.0f, 1.0f},
}};
constexpr nn::util::MatrixRowMajor4x4f kTextureBiasZeroToOne = {{
    {0.5f, 0.0f, 0.0f, 0.5f},
    {0.0f, -0.5f, 0.0f, 0.5f},
    {0.0f, 0.0f, 1.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 1.0f},
}};

/// The map size over the divisor as the engine divides: 0 for a zero divisor, and the negation of the least
/// integer is itself
s32 DivideMapSize(s32 size, s32 divisor) {
    if (divisor == 0) return 0;
    if (divisor == -1) return static_cast<s32>(0u - static_cast<u32>(size));
    return size / divisor;
}

// ---- matrices of the LiSPSM fit

using Matrix44 = nn::util::MatrixRowMajor4x4f;

Matrix44 Multiply(const Matrix44& a, const Matrix44& b) {
    Matrix44 out = {};
    for (s32 r = 0; r < 4; ++r) {
        for (s32 c = 0; c < 4; ++c) {
            out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c] + a.m[r][3] * b.m[3][c];
        }
    }
    return out;
}

Matrix44 ToMatrix44(const nn::util::MatrixRowMajor4x3f& m) {
    return {{
        {m.m[0][0], m.m[0][1], m.m[0][2], m.m[0][3]},
        {m.m[1][0], m.m[1][1], m.m[1][2], m.m[1][3]},
        {m.m[2][0], m.m[2][1], m.m[2][2], m.m[2][3]},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
}

/// Swaps y and z
constexpr Matrix44 kSwapYZ = {{
    {1.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, 1.0f, 0.0f},
    {0.0f, 1.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 1.0f},
}};

/// Negates z
constexpr Matrix44 kFlipZ = {{
    {1.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 1.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, -1.0f, 0.0f},
    {0.0f, 0.0f, 0.0f, 1.0f},
}};

/// sead's frustum projection matrix
Matrix44 CalcFrustumMatrix(f32 nearZ, f32 farZ, f32 top, f32 bottom, f32 left, f32 right, sead::DepthMode depthMode) {
    Matrix44 m = {};
    m.m[0][0] = nearZ * (2.0f / (right - left));
    m.m[0][2] = (right + left) / (right - left);
    m.m[1][1] = nearZ * (2.0f / (top - bottom));
    m.m[1][2] = (bottom + top) / (top - bottom);
    const f32 invRange = 1.0f / (farZ - nearZ);
    if (depthMode == sead::DepthMode::kMinusOneToOne) {
        m.m[2][2] = -((nearZ + farZ) * invRange);
        m.m[2][3] = farZ * -2.0f * invRange * nearZ;
    } else if (depthMode == sead::DepthMode::kZeroToOne) {
        m.m[2][2] = -(farZ * invRange);
        m.m[2][3] = -(farZ * invRange) * nearZ;
    }
    m.m[3][2] = -1.0f;
    return m;
}

/// A unit vector of the plane through dir; false (no warp) when its length is zero or not above 0
bool Normalize(nn::util::Float3* pOut, f32* pLength, const nn::util::Float3& v) {
    *pLength = nn::util::VectorNormalize(pOut, v);
    return *pLength > 0.0f;
}

/// The plain box fit of the body through the light view and proj into planesView / planesProj
void FitShadowCascadeBox(ShadowCascadeRecord& record, const Matrix44& proj, s32 type, const s32* pTexelGrid) {
    const ShadowBody& body = record.body;
    if (body.lists[body.current < 2 ? body.current : 0].count < 1) return;
    ShadowBox box = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    CalcShadowBodyLightBox(&box, body, proj, record.lightView);
    nn::util::Float3& min = box.min;
    nn::util::Float3& max = box.max;
    if (min.x > max.x || min.y > max.y || min.z > max.z) return;

    const bool snap = type == ShadowMatrixCalcType::Type2 && (record.fitType & ShadowFitFlag::Lit) != 0;
    f32 width = max.x - min.x;
    f32 height = max.y - min.y;
    f32 depth = max.z - min.z;
    if (width <= 0.0f) width = 1.0f;
    if (height <= 0.0f) height = 1.0f;
    if (depth <= 0.0f) depth = 1.0f;
    if (!snap) {
        record.fitOffset = {0.0f, 0.0f};
        record.fitScale = {1.0f, 1.0f};
    } else {
        // The box centred on the body's diameter; the fitted box within it
        const f32 centreX = (max.x + min.x) * 0.5f;
        const f32 centreY = (max.y + min.y) * 0.5f;
        const f32 halfDiameter = body.diameter * 0.5f;
        const f32 lowX = centreX - halfDiameter;
        const f32 lowY = centreY - halfDiameter;
        record.fitOffset = {(min.x - lowX) / width, (min.y - lowY) / height};
        record.fitScale = {(max.x - min.x) / width, (max.y - min.y) / height};
        min.x = lowX;
        min.y = lowY;
        max.x = centreX + halfDiameter;
        max.y = centreY + halfDiameter;
    }

    // The box to -1..1
    Matrix44 fit = {{
        {2.0f / width, 0.0f, 0.0f, -max.x / width - min.x / width},
        {0.0f, 2.0f / height, 0.0f, -max.y / height - min.y / height},
        {0.0f, 0.0f, 2.0f / depth, -max.z / depth - min.z / depth},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
    if (snap) {
        const f32 halfTexelsX = static_cast<f32>(pTexelGrid[0]) * 0.5f;
        const f32 halfTexelsY = static_cast<f32>(pTexelGrid[1]) * 0.5f;
        fit.m[0][3] = nn::util::math::floor(halfTexelsX * fit.m[0][3]) / halfTexelsX;
        fit.m[1][3] = nn::util::math::floor(halfTexelsY * fit.m[1][3]) / halfTexelsY;
    }
    // The depth range
    Matrix44 depthRange = {{
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
    if (agl::s_GraphicsDepthMode == 1) {
        depthRange.m[2][2] = 0.5f;
        depthRange.m[2][3] = 0.5f;
    }
    record.planesView = record.lightView;
    record.planesProj = Multiply(depthRange, Multiply(fit, proj));
}

/// The LiSPSM warp of the light projection (proj) toward the camera; false when it cannot be built
bool CalcLispsmProjection(Matrix44* pOut,
                          ShadowCascadeRecord& record,
                          const nn::util::MatrixRowMajor4x3f& cameraView,
                          f32 nearMargin,
                          f32 farMargin) {
    const Matrix44& proj = record.lightProj;
    const nn::util::MatrixRowMajor4x3f& lightView = record.lightView;
    const nn::util::Float3 viewDir = ViewForward(cameraView);
    const nn::util::Float3 nearest = CalcShadowBodyNearestPoint(record.body, record.samePointEpsilon, cameraView);
    nn::util::MatrixRowMajor4x3f invCamera = {};
    nn::util::MatrixInverse(&invCamera, cameraView);

    // The view direction in light space after the projection: the warp looks along it
    const nn::util::Float3 projected = ProjectShadowPoint(proj, Transform(lightView, viewDir));
    nn::util::Float3 warpDir = {projected.x, projected.y, 0.0f};
    f32 length = 0.0f;
    if (!Normalize(&warpDir, &length, warpDir)) return false;
    LookAt(&record.warpView, {0.0f, 0.0f, 0.0f}, {warpDir.x, 0.0f, warpDir.y}, {0.0f, 1.0f, 0.0f});

    // H: light space to the warp's (y and z swapped), M: world to it
    const Matrix44 lookAt = ToMatrix44(record.warpView);
    const Matrix44 warpLight = Multiply(Multiply(lookAt, kSwapYZ), proj);
    const Matrix44 warpWorld = Multiply(warpLight, ToMatrix44(lightView));
    ShadowBox box = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    CalcShadowBodyLightBox(&box, record.body, warpLight, lightView);
    Matrix44 invWarpWorld = {};
    nn::util::MatrixInverse(&invWarpWorld, warpWorld);

    // The view direction in warp space (as a row vector)
    const auto& mi = invWarpWorld.m;
    const nn::util::Float3 dir = {
        mi[0][0] * viewDir.x + mi[1][0] * viewDir.y + mi[2][0] * viewDir.z,
        mi[0][1] * viewDir.x + mi[1][1] * viewDir.y + mi[2][1] * viewDir.z,
        mi[0][2] * viewDir.x + mi[1][2] * viewDir.y + mi[2][2] * viewDir.z,
    };
    nn::util::Float3 unitDir = {};
    f32 dirLength = 0.0f;
    if (!Normalize(&unitDir, &dirLength, dir)) return false;

    // The projection centre: the nearest point's x in warp space, its depth along the view direction
    const nn::util::Float3 nearestWorld = Transform(invCamera, nearest);
    const nn::util::Float3 nearestLight = Transform(lightView, nearestWorld);
    const nn::util::Float3 nearestWarp = ProjectShadowPoint(warpLight, nearestLight);
    const f32 centreX = nearestWarp.x;
    const f32 maxZ = box.max.z;
    const f32 minZ = box.min.z;
    f32 centreY = nearestWarp.y;
    if (nn::util::math::fabs(unitDir.y) > FLT_EPSILON) {
        // (in double: the terms cancel)
        const f64 t = static_cast<f64>(nn::util::VectorDot(viewDir, nearestWorld) / dirLength) / unitDir.y;
        if (nn::util::math::fabs(centreX) > FLT_EPSILON) {
            const f64 slope = static_cast<f64>(unitDir.z) * static_cast<f64>(maxZ / centreX) / unitDir.y +
                              static_cast<f64>(unitDir.x / unitDir.y);
            centreY = static_cast<f32>(t - slope * centreX);
        } else {
            centreY = static_cast<f32>(t - static_cast<f64>(unitDir.z * maxZ / unitDir.y));
        }
    }

    // The camera-space depths of the box's ends
    const nn::util::Float3 farEnd = ProjectShadowPoint(invWarpWorld, {centreX, centreY, maxZ});
    const nn::util::Float3 nearEnd = ProjectShadowPoint(invWarpWorld, {centreX, centreY, minZ});
    const f32 zFar = Transform(cameraView, farEnd).z;
    const f32 zNear = Transform(cameraView, nearEnd).z;
    const bool swapped = zNear > zFar;
    const f32 startZ = swapped ? minZ : maxZ;
    const f32 z1 = swapped ? -zFar : -zNear;
    const f32 z0 = swapped ? -zNear : -zFar;
    if (zFar == zNear || !(zFar * zNear > 0.0f)) return false;

    // The optimal near distance n of the warp
    f32 lo = nn::util::math::fabs(nearMargin) + record.nearDistance;
    if (z0 > lo) lo = z0;
    if (lo < 0.0f) lo = 0.0f;
    f32 hi = record.farDistance - nn::util::math::fabs(farMargin);
    if (z1 < hi) hi = z1;
    if (hi < 0.0f) hi = 0.0f;
    if (!(lo * hi >= 0.0f)) return false;
    const f32 depth = maxZ - minZ;
    const f32 n = depth / (z1 - z0) * (z0 + nn::util::math::sqrt(lo * hi));
    const f32 f = depth + n;
    if (n == f) return false;

    // The warp: the frustum (n, f) from the projection centre moved back by n
    const Matrix44 translate = {{
        {1.0f, 0.0f, 0.0f, -centreX},
        {0.0f, 1.0f, 0.0f, -centreY},
        {0.0f, 0.0f, 1.0f, -startZ - n},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
    const Matrix44 frustum = CalcFrustumMatrix(n, f, 1.0f, -1.0f, -1.0f, 1.0f, agl::GetGraphicsDepthMode());
    record.warpProj = Multiply(Multiply(kFlipZ, frustum), translate);
    *pOut = Multiply(Multiply(Multiply(Multiply(kSwapYZ, record.warpProj), lookAt), kSwapYZ), proj);
    return true;
}

}  // namespace

nn::util::Float3 CalcShadowBodyNearestPoint(const ShadowBody& body, f32 epsilon, const nn::util::MatrixRowMajor4x3f& view) {
    const ShadowBodyPolygonList& list = body.lists[body.current < 2 ? body.current : 0];
    nn::util::Float3 nearest = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    f32 count = 0.0f;
    for (s32 i = 0; i < list.count; ++i) {
        const ShadowBodyPolygon* pPolygon = list.At(i);
        for (s32 k = 0; k < pPolygon->count; ++k) {
            const nn::util::Float3 p = Transform(view, pPolygon->At(k));
            const f32 dz = nearest.z - p.z;
            if (dz >= -epsilon && dz <= epsilon) {
                // as near as the nearest: averaged in
                const f32 invCount = 1.0f / (count + 1.0f);
                nearest = {
                    invCount * (count * nearest.x + p.x),
                    invCount * (count * nearest.y + p.y),
                    invCount * (count * nearest.z + p.z),
                };
                count += 1.0f;
            } else if (p.z > nearest.z) {
                nearest = p;
                count = 1.0f;
            }
        }
    }
    return nearest;
}

void CalcShadowBodyLightBox(ShadowBox* pBox,
                            const ShadowBody& body,
                            const nn::util::MatrixRowMajor4x4f& proj,
                            const nn::util::MatrixRowMajor4x3f& view) {
    const ShadowBodyPolygonList& list = body.lists[body.current < 2 ? body.current : 0];
    for (s32 i = 0; i < list.count; ++i) {
        const ShadowBodyPolygon* pPolygon = list.At(i);
        for (s32 k = 0; k < pPolygon->count; ++k) {
            const nn::util::Float3 p = ProjectShadowPoint(proj, Transform(view, pPolygon->At(k)));
            if (pBox->min.x > p.x) pBox->min.x = p.x;
            if (pBox->min.y > p.y) pBox->min.y = p.y;
            if (pBox->min.z > p.z) pBox->min.z = p.z;
            if (pBox->max.x < p.x) pBox->max.x = p.x;
            if (pBox->max.y < p.y) pBox->max.y = p.y;
            if (pBox->max.z < p.z) pBox->max.z = p.z;
        }
    }
}

void FitShadowCascade(ShadowCascadeRecord& record,
                      const nn::util::MatrixRowMajor4x3f& cameraView,
                      u32 typeIndex,
                      const s32* pTexelGrid,
                      f32 nearMargin,
                      f32 farMargin) {
    const s32 type = static_cast<s32>(typeIndex < ShadowMatrixCalcType::Count ? typeIndex : 0);
    Matrix44 proj = record.lightProj;
    if (type == ShadowMatrixCalcType::Type0) {
        Matrix44 warped = {};
        if (CalcLispsmProjection(&warped, record, cameraView, nearMargin, farMargin)) proj = warped;
    }
    FitShadowCascadeBox(record, proj, type, pTexelGrid);
}

void ShadowCascadeRecord::CalcLitBox(ShadowBox* pOut, const ShadowBox& box) const {
    *pOut = CalcShadowBoxLightExtent(lightView, cornerMin, cornerMax, box);
}

void ShadowCascadeRecord::CalcLitSphereBox(ShadowBox* pOut, const nn::util::Float4& sphere) const {
    const ShadowBox box = {{sphere.x - sphere.w, sphere.y - sphere.w, sphere.z - sphere.w},
                           {sphere.x + sphere.w, sphere.y + sphere.w, sphere.z + sphere.w}};
    CalcLitBox(pOut, box);
}

void ShadowCascadeRecord::CalcPlainBox(ShadowBox* pOut, const ShadowBox& box) const {
    *pOut = CalcShadowBoxProjectedExtent(lightView, lightProj, box);
}

void ShadowCascadeRecord::CalcPlainSphereBox(ShadowBox* pOut, const nn::util::Float4& sphere) const {
    const ShadowBox box = {{sphere.x - sphere.w, sphere.y - sphere.w, sphere.z - sphere.w},
                           {sphere.x + sphere.w, sphere.y + sphere.w, sphere.z + sphere.w}};
    CalcPlainBox(pOut, box);
}

void SetupShadowCascade(ShadowCascadeRecord& record,
                        const ShadowCascadeFitState& state,
                        const nn::util::MatrixRowMajor4x3f& cameraView,
                        const nn::util::MatrixRowMajor4x4f& cameraProj,
                        f32 nearDistance,
                        f32 farDistance,
                        f32 samePointEpsilon) {
    record.nearDistance = nearDistance;
    record.farDistance = farDistance;
    if (record.matrixCalcType == ShadowMatrixCalcType::Type2) {
        CalcCascadeLightBasisFixedUp(state, &record.lightView, &record.lightProj, kShadowUp);
    } else {
        CalcCascadeLightBasis(state, &record.lightView, &record.lightProj, cameraView);
    }
    record.samePointEpsilon = samePointEpsilon;
    CalcShadowSliceBody(record.body, cameraView, cameraProj, nearDistance, farDistance);
    record.cameraView = cameraView;
    record.cameraProj = cameraProj;
    record.planes.planeCount = 0;
    record.fitType = state.fitType;

    if (state.fitType == ShadowFitFlag::Lit) {
        record.boxFunction = &ShadowCascadeRecord::CalcLitBox;
        record.sphereFunction = &ShadowCascadeRecord::CalcLitSphereBox;
        FitShadowCascade(record, record.cameraView, ShadowMatrixCalcType::Type1, kTexelGridOne, 0.0f, 0.0f);

        // The camera slice's planes, extruded along the light
        const nn::util::Float3 lightDir = ViewForward(record.lightView);
        const auto& p = record.cameraProj.m;
        const f32 nearZ = (p[2][3] - p[2][2] * record.nearDistance) / (p[3][3] - p[3][2] * record.nearDistance);
        const f32 farZ = (p[2][3] - p[2][2] * record.farDistance) / (p[3][3] - p[3][2] * record.farDistance);
        BuildCascadePlanes(record.planes, record.cameraView, record.cameraProj, &lightDir, true, nearZ, farZ);

        // The corners of the light basis' box with the least and the greatest x, y, z (the last of equals)
        const ShadowBox ndc = {{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
        nn::util::Float3 corners[8];
        BuildBoxCorners(corners, ndc);
        nn::util::Float3 min = {FLT_MAX, FLT_MAX, FLT_MAX};
        nn::util::Float3 max = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
        for (s32 k = 0; k < 3; ++k) {
            record.cornerMin[k] = -1;
            record.cornerMax[k] = -1;
        }
        for (s32 c = 0; c < 8; ++c) {
            const nn::util::Float3 v = Transform(record.lightView, corners[c]);
            min = {min.x > v.x ? v.x : min.x, min.y > v.y ? v.y : min.y, min.z > v.z ? v.z : min.z};
            max = {max.x < v.x ? v.x : max.x, max.y < v.y ? v.y : max.y, max.z < v.z ? v.z : max.z};
            if (min.x == v.x) record.cornerMin[0] = c;
            if (min.y == v.y) record.cornerMin[1] = c;
            if (min.z == v.z) record.cornerMin[2] = c;
            if (max.x == v.x) record.cornerMax[0] = c;
            if (max.y == v.y) record.cornerMax[1] = c;
            if (max.z == v.z) record.cornerMax[2] = c;
        }
    } else {
        record.boxFunction = &ShadowCascadeRecord::CalcPlainBox;
        record.sphereFunction = &ShadowCascadeRecord::CalcPlainSphereBox;
        record.planesView = record.lightView;
        record.planesProj = record.lightProj;
        BuildCascadePlanes(record.planes, record.planesView, record.planesProj, nullptr, false, -1.0f, 1.0f);
    }

    for (ShadowBox& box : record.boxes) box = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
}

void ShadowCascadeRecord::MergeCasterBoxes() {
    unionBox = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    for (s32 k = 0; k < 6; ++k) {
        const ShadowBox& caster = boxes[k];
        if (!IsEmpty(caster)) {
            ShadowBox lightBox = {{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
            (this->*boxFunction)(&lightBox, caster);
            Merge(&boxes[6 + k], lightBox);
        }
        const ShadowBox& merged = boxes[6 + k];
        if (unionBox.min.x > merged.min.x) unionBox.min.x = merged.min.x;
        if (unionBox.min.y > merged.min.y) unionBox.min.y = merged.min.y;
        if (unionBox.min.z > merged.min.z) unionBox.min.z = merged.min.z;
        if (unionBox.max.x < merged.max.x) unionBox.max.x = merged.max.x;
        if (unionBox.max.y < merged.max.y) unionBox.max.y = merged.max.y;
        if (unionBox.max.z < merged.max.z) unionBox.max.z = merged.max.z;
    }
}

void ShadowCascadeRecord::ClipBodyByBoxFaces(const nn::util::Float3 corners[8], u32 faceMask) {
    const nn::util::Float3 centre = {
        (corners[0].x + corners[6].x) * 0.5f,
        (corners[0].y + corners[6].y) * 0.5f,
        (corners[0].z + corners[6].z) * 0.5f,
    };
    for (s32 k = 0; k < 6; ++k) {
        if ((faceMask & (1u << k)) == 0) continue;
        const BoxFace& face = kBoxFaces[k];
        const nn::util::Float3& a = corners[face.a];
        nn::util::Float3 u = {}, v = {}, n = {};
        nn::util::VectorSubtract(&u, corners[face.c], a);
        nn::util::VectorNormalize(&u, u);
        nn::util::VectorSubtract(&v, corners[face.b], a);
        nn::util::VectorNormalize(&v, v);
        nn::util::VectorCross(&n, u, v);
        if (!(nn::util::VectorNormalize(&n, n) > 0.0f) || !IsUnit(n)) continue;

        // The face's plane, turned away from the centre
        const f32 d = nn::util::VectorDot(n, a);
        nn::util::Float4 plane = {n.x, n.y, n.z, d};
        if (nn::util::VectorDot(n, centre) > d) plane = {-n.x, -n.y, -n.z, -d};
        ClipShadowBodyPlane(body, samePointEpsilon, plane);
    }
}

void ShadowCascadeRecord::ClipBodyByBox(const ShadowBox& box, const nn::util::MatrixRowMajor4x3f& toWorld,
                                        u32 faceMask) {
    nn::util::Float3 corners[8];
    BuildBoxCorners(corners, box);
    for (nn::util::Float3& corner : corners) corner = Transform(toWorld, corner);
    ClipBodyByBoxFaces(corners, faceMask);
}

void ShadowCascadeRecord::ClipBodyByBox(const ShadowBox& box, const nn::util::MatrixRowMajor4x4f& toWorld,
                                        u32 faceMask) {
    nn::util::Float3 corners[8];
    BuildBoxCorners(corners, box);
    for (nn::util::Float3& corner : corners) corner = ProjectShadowPoint(toWorld, corner);
    ClipBodyByBoxFaces(corners, faceMask);
}

void ShadowCascadeRecord::FitToCasters(s32 gridWidth, s32 gridHeight, f32 nearOffset, f32 farOffset) {
    const Matrix44 lightViewProj = MultiplyProjView(lightProj, lightView);
    MergeCasterBoxes();

    // The body clipped to the casters' union: in the light view's space when lit (its front face, toward the light,
    // kept open), else in the light projection's
    if (!IsEmpty(unionBox)) {
        if (fitType == ShadowFitFlag::Lit) {
            nn::util::MatrixRowMajor4x3f invView = {};
            nn::util::MatrixInverse(&invView, lightView);
            ClipBodyByBox(unionBox, invView, 0xfeu);
        } else {
            Matrix44 invViewProj = {};
            nn::util::MatrixInverse(&invViewProj, lightViewProj);
            ClipBodyByBox(unionBox, invViewProj, 0xffu);
        }
    }
    if (static_cast<s32>(body.CurrentList().capacity) <= 0) AddShadowBodyBoxFaces(body);
    if ((fitType & ShadowFitFlag::Lit) == 0) {
        // Unlit: also to the light basis' box
        Matrix44 invViewProj = {};
        nn::util::MatrixInverse(&invViewProj, lightViewProj);
        ClipBodyByBox({{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}}, invViewProj, 0xffu);
    }

    const u32 type = matrixCalcType == ShadowMatrixCalcType::Type2   ? 2u
                     : matrixCalcType == ShadowMatrixCalcType::Type1 ? 1u
                                                                     : 0u;
    const s32 grid[2] = {gridWidth, gridHeight};
    FitShadowCascade(*this, cameraView, type, grid, nearOffset, farOffset);

    const u32 depthMode = agl::s_GraphicsDepthMode;
    const Matrix44& bias = depthMode == 0 ? kTextureBiasMinusOneToOne
                           : depthMode == 1 ? kTextureBiasZeroToOne
                                            : GetShadowTextureBias();
    texMatrix = Multiply(bias, MultiplyProjView(planesProj, lightView));
}

void SunShadow::FitCascades() {
    const s32 count = cascadeCount;
    const s32 gridWidth = DivideMapSize(target.mapWidth, mapDivisor);
    const s32 gridHeight = DivideMapSize(target.mapHeight, mapDivisor);
    for (s32 k = 0; k < count; ++k) {
        const f32 nearOffset = k == 0 ? lispsmNearOffset : 0.0f;
        const f32 farOffset = k == count - 1 ? lispsmFarOffset : 0.0f;
        GetRecord(k).FitToCasters(gridWidth, gridHeight, nearOffset, farOffset);
    }
}

void SunShadow::ClipCascadeBodies(const nn::util::Float4& plane) {
    const nn::util::Float4 inside = {-plane.x, -plane.y, -plane.z, -plane.w};
    for (s32 k = 0; k < cascadeCount; ++k) {
        ShadowCascadeRecord& record = GetRecord(k);
        ClipShadowBodyPlane(record.body, record.samePointEpsilon, inside);
    }
}

void CalcSunLightFit(ShadowCascadeFitState* pState, const nn::util::Float3& lightDir) {
    nn::util::Float3 dir = {};
    nn::util::VectorNormalize(&dir, lightDir);

    // The up: the x axis crossed with the light, or, when that is (nearly) zero or parallel to it, the z axis'
    nn::util::Float3 up = {};
    nn::util::VectorCross(&up, dir, kAxisX);
    const f32 length = nn::util::VectorNormalize(&up, up);
    if (length < FLT_EPSILON || nn::util::math::fabs(nn::util::VectorDot(up, dir)) > kParallelCosine) {
        nn::util::VectorCross(&up, dir, kAxisZ);
    }
    CalcLightViewLookAt(&pState->lightView, {0.0f, 0.0f, 0.0f}, lightDir, up);
    pState->lightProj = kLookDownZ;
    pState->fitType = ShadowFitFlag::Lit;
}

void SunShadowModule::UpdateSunShadow(const RmViewRecord& element) {
    const DepthShadowParam& param = *pParam;
    if (param.createDepthShadow != 1 || param.enableSunShadow != 1 || (param.disableFlags & 1) != 0) return;
    const u32 view = element.viewSlot;
    const u32 viewBit = 1u << (view & 31);
    if ((viewEnable & viewBit) == 0) return;

    // The camera: the holder's, or its attachment's
    const ViewCameraHolder& holder = *element.pCameraHolder;
    const bool hasAttachment = holder.GetUsedAttachment() != nullptr;
    const nn::util::MatrixRowMajor4x3f* pView = nullptr;
    if ((flags & SunShadowModuleFlag::MainCamera) == 0 && hasAttachment) {
        pView = &holder.pAttachment->view;
    } else {
        pView = &(holder.pCamera != nullptr ? *holder.pCamera : GetDefaultCamera()).getViewMatrix();
    }
    sead::Projection& projection = hasAttachment                    ? *holder.pAttachment->pProjection
                                   : holder.pProjection != nullptr ? *holder.pProjection
                                                                   : GetDefaultProjection();
    const nn::util::MatrixRowMajor4x4f* pProj = &projection.GetProjectionMatrix(agl::GetGraphicsDepthMode());

    SunShadow& shadow = pShadows[view < shadowCount ? view : 0];
    shadow.target.SyncViews(shadow.GetClampedCascadeCount());
    viewMask = param.viewMaskEnable == 1 ? viewMask | viewBit : viewMask & ~viewBit;

    // The override: the module's camera for the override views
    if ((overrideEnable & 1) != 0 && pOverrideA != nullptr && pOverrideB != nullptr) {
        const s32 index = static_cast<s32>(view);
        bool overridden = false;
        if (index == overrideShadowView) {
            shadow.target.viewOverride = 1;
            if ((holder.flags8e9 & ViewCameraHolder::Flag8e9_KeepTarget) == 0) {
                AllocateSunShadowTarget(&shadow.target, nullptr, shadow.GetClampedCascadeCount(), shadow.allocArg);
            }
            overridden = true;
        }
        if (index == overrideMaskView) {
            viewMask &= ~viewBit;
            overridden = true;
        }
        if (overridden) {
            pView = &overrideFrustum.view;
            pProj = &overrideFrustum.projection;
        }
    }

    // The light: its direction for the view and the fit state looking along it
    nn::util::Float3 lightDir = {-0.0f, -1.0f, -0.0f};
    if (pLightSource != nullptr) {
        SunLight* pLight = GetSunLight(pLightSource);
        SunLightViewArgs args;
        args.view = *pView;
        nn::util::MatrixInverse(&args.inverseView, *pView);
        args.projection = *pProj;
        UpdateSunLightView(pLight, &args, view);
        nn::util::VectorNormalize(&lightDir, pLight->pDirections[view < pLight->directionCount ? view : 0]);
        shadow.hasLightFit = 1;
        CalcSunLightFit(&shadow.fitState, lightDir);
    }

    // The splits from the parameters (past the fourth: the first's)
    if ((flags & SunShadowModuleFlag::KeepSplits) == 0) {
        const s32 count = shadow.cascadeCount;
        for (s32 k = 0; k < count; ++k) shadow.pCascadeNear[k] = param.cascadeNear[k < 4 ? k : 0].value;
        shadow.pCascadeNear[count] = param.cascadeFar;
    }

    // The LiSPSM offsets: the near one for a light across the view, the far one along it
    nn::util::Float3 forward = {};
    nn::util::VectorNormalize(&forward, {-pView->m[2][0], -pView->m[2][1], -pView->m[2][2]});
    const f32 alignment = nn::util::math::fabs(nn::util::VectorDot(forward, lightDir));
    const bool raw = (flags & SunShadowModuleFlag::RawLispsmOffsets) != 0;
    shadow.lispsmNearOffset = raw ? param.lispsmNearScale : param.lispsmNearScale * (1.0f - alignment);
    shadow.lispsmFarOffset = raw ? param.lispsmFarScale : param.lispsmFarScale * alignment;

    shadow.SetupCascades(*pView, *pProj);

    // The clip planes: the parameters', then the module's
    for (s32 k = 0; k < 4; ++k) {
        if ((pParam->clipPlaneMask & (1u << k)) == 0) continue;
        const DepthShadowClipPlaneParam& clip = pParam->clipPlanes[k];
        nn::util::Float3 normal = {};
        nn::util::VectorNormalize(&normal, clip.normal);
        shadow.ClipCascadeBodies({normal.x, normal.y, normal.z, clip.d});
    }
    for (s32 k = 0; k < clipPlaneCount; ++k) {
        const ShadowClipPlane& clip = pClipPlanes[static_cast<u32>(k) < static_cast<u32>(clipPlaneCount) ? k : 0];
        if ((clip.enabled & 1) != 0) shadow.ClipCascadeBodies(clip.plane);
    }

    for (s32 k = 0; k < shadow.cascadeCount; ++k) RefitShadowCascade(shadow.GetRecord(k));

    if (pParam->writeLightDirection != 1 || pLightReceiver == nullptr || (pLightReceiver->flags & 1) == 0) return;
    LightDirectionRecord& record =
        pLightReceiver->pRecords[view < pLightReceiver->recordCount ? view : 0];
    record.direction = lightDir;
    record.directionW = 0.0f;
}

void SunShadowQuality::UpdateSplits(u32 view, const sead::Frustum& camera, const ShadowDepthRange* pDepthRange,
                                     const ShadowDepthSource& depthSource, ShadowLayoutTarget* pLayoutTarget) {
    if (pContext == nullptr) return;
    SunShadowModule& module = pContext->shadowModule;
    SunShadowFocusView& focusView = pViews[view < viewCount ? view : 0];
    focusView.flags &= ~1u;

    // ForceLowRes sets LowRes; without HalfOffset there is no LowRes
    u32 f = flags;
    if ((f & SunShadowQualityFlag::ForceLowRes) != 0) {
        f = (f & ~(SunShadowQualityFlag::ForceLowRes | SunShadowQualityFlag::LowRes)) | SunShadowQualityFlag::LowRes;
    }
    if ((f & SunShadowQualityFlag::HalfOffset) == 0) f &= ~(SunShadowQualityFlag::HalfOffset | SunShadowQualityFlag::LowRes);
    flags = f;

    focusView.fovyRatio = Clamp01(kFovyRatioBase + kFovyRatioScale * camera.tanHalfFovy);
    const f32 focus = focusView.focus < focusMax ? focusView.focus : focusMax;
    const f32 farStart = (flags & SunShadowQualityFlag::HalfOffset) != 0 ? farStartHalf : farEnd;
    const f32 focusExcess = focus - focusBase < 0.0f ? 0.0f : focus - focusBase;
    f32 nearDistance = camera.nearZ > nearMin ? camera.nearZ : nearMin;

    // With a valid depth range: the camera's side clip planes and the near from the depth
    const bool depthValid = pDepthRange != nullptr && (pDepthRange->flags & 0x21) == 1;
    u8 clipEnable = 0;
    if (depthValid) {
        clipEnable = (flags & SunShadowQualityFlag::ClipPlanes) != 0 ? 1 : 0;
        if ((flags & SunShadowQualityFlag::ClipPlanes) != 0) {
            // The planes facing out along the camera's x and y axes, FLT_MAX - clipOffset away
            const f32 distance = FLT_MAX - clipOffset;
            const nn::util::Float3 axes[4] = {{1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
            for (s32 k = 0; k < 4; ++k) {
                const auto& m = camera.inverseView.m;
                const nn::util::Float3& a = axes[k];
                const nn::util::Float3 normal = {m[0][0] * a.x + m[0][1] * a.y, m[1][0] * a.x + m[1][1] * a.y,
                                                 m[2][0] * a.x + m[2][1] * a.y};
                const nn::util::Float3 point = Transform(camera.inverseView, {a.x * distance, a.y * distance, 0.0f});
                module.GetClipPlane(k).plane = {normal.x, normal.y, normal.z, nn::util::VectorDot(normal, point)};
            }
        }
        if ((flags & SunShadowQualityFlag::DepthNear) != 0) {
            const f32 depth = depthSource.depth < pDepthRange->depthMax ? depthSource.depth : pDepthRange->depthMax;
            nearDistance = depth - depthNearOffset;
        }
    }
    for (s32 k = 0; k < 4; ++k) module.GetClipPlane(k).enabled = clipEnable;
    for (s32 k = 3; k < 6; ++k) module.GetClipPlane(k).enabled = 0;

    // The splits: the near, the focus, a middle one and the far
    f32 split[4];
    split[0] = nearMax < nearDistance ? nearMax : nearDistance;
    const f32 offset = (flags & SunShadowQualityFlag::HalfOffset) != 0 ? 0.5f : focusOffset;
    split[1] = focus + offset * focusOffsetScale;
    farLerped = farStart + (farEnd - farStart) * focusView.fovyRatio;
    const f32 farUnclamped = farLerped - farMargin + focusExcess;
    f32 farDistance = farUnclamped < camera.farZ ? farUnclamped : camera.farZ;
    const f32 farLeast = farMinOffset + split[1];
    farDistance = farLeast > farDistance ? farLeast : farDistance;
    farDistance += farMargin;
    split[2] = split[1] + (farDistance - split[1]) * midSplit;
    split[3] = farDistance;
    const bool dropLast = farDistance < farUnclamped && (flags & SunShadowQualityFlag::DropLast) != 0;
    const u32 count = static_cast<u32>(cascadeCount) - (dropLast ? 1u : 0u);
    farMax = farDistance > farEnd ? farDistance : farEnd;

    // The map size row and the cascade layout (forced to 2 or 3 per slice, else the count)
    const u16* sizes = &mapSizes[0][0] + 3 * qualityLevel;
    u32 lowSize = 0, highSize = 0, layout = count;
    f32 sizeRatio = 1.0f;
    bool forced = false;
    const u32 lowResFlags = SunShadowQualityFlag::HalfOffset | SunShadowQualityFlag::LowRes;
    if ((flags & lowResFlags) == lowResFlags) {
        lowSize = highSize = sizes[2];
        sizeRatio = Clamp01(kLowResRatioBase + kLowResRatioScale * camera.tanHalfFovy);
        if ((flags & SunShadowQualityFlag::Force2Level) != 0 && qualityLevel != 2) forced = true, layout = 2;
    } else {
        lowSize = sizes[1];
        highSize = sizes[0];
        if ((flags & SunShadowQualityFlag::Force2) != 0) {
            forced = true, layout = 2;
        } else if ((flags & SunShadowQualityFlag::Force2Soft) != 0 && ((focusView.flags & 2) != 0 || softness >= 0.5f)) {
            forced = true, layout = 2;
        } else if ((flags & SunShadowQualityFlag::Force3) != 0) {
            forced = true, layout = 3;
        }
    }
    focusView.layout = static_cast<u8>(layout);
    focusView.layoutCopy = static_cast<u8>(layout);
    SunShadow& shadow = module.pShadows[view < module.shadowCount ? view : 0];
    shadow.target.layersPerSlice = static_cast<u8>(layout);
    shadow.target.flags750 = static_cast<u8>((shadow.target.flags750 & ~ShadowTargetFlag::SliceByLayers) |
                                             (forced ? ShadowTargetFlag::SliceByLayers : 0));
    if (pLayoutTarget != nullptr) {
        ShadowLayoutRecord& record =
            pLayoutTarget->pRecords[view < pLayoutTarget->recordCount ? view : 0];
        record.layout = focusView.layout;
        record.layoutCopy = focusView.layoutCopy;
    }

    // The map size: lerped between the row's sizes, scaled by the view's shadow ratio, rounded up to 8
    s32 size = static_cast<s32>(sizeRatio * static_cast<f32>(static_cast<s32>(highSize - lowSize)) +
                                static_cast<f32>(lowSize));
    if ((flags & SunShadowQualityFlag::ResoScale) != 0 && qualityLevel != 2) {
        const f32 ratio = Clamp01((focusView.shadowRatio - resoRatioStart) / (resoRatioEnd - resoRatioStart));
        const f32 scale = 1.0f + ratio * (resoScaleMin - 1.0f);
        size = static_cast<s32>(scale * static_cast<f32>(size));
    }
    const s32 size8 = static_cast<s32>((static_cast<u32>(size) + 7) & ~7u);
    mapWidth = size8;
    mapHeight = size8;
    shadow.target.mapWidth = size8;
    shadow.target.cascadeCountCopy = static_cast<s32>(count);
    shadow.target.mapHeight = static_cast<s32>((static_cast<u32>(mapHeight) + 7) & ~7u);

    // The sun shadow's cascades: the count, the splits and margins, the records' calc types, the skip limits
    const s32 records = static_cast<s32>(shadow.recordCount);
    const s32 clamped = static_cast<s32>(count) < records ? static_cast<s32>(count) : records;
    shadow.cascadeCount = clamped > 1 ? clamped : 1;
    if (static_cast<s32>(count) >= 1) {
        const f32 skipLimit = skipLimitStart + (skipLimitEnd - skipLimitStart) * screen;
        shadow.pCascadeNear[0] = split[0];
        shadow.pMargins[0] = GetCascadeMargin(0);
        module.cascadeLimits[0].skipLimit = skipLimit;
        shadow.pRecords[0].matrixCalcType = (flags & SunShadowQualityFlag::PlainFirst) != 0
                                                ? ShadowMatrixCalcType::Type0
                                                : ShadowMatrixCalcType::Type1;
        for (u32 k = 1; k < count; ++k) {
            // (count is at most 3 in the game; past the four splits the engine reads its stack)
            shadow.pCascadeNear[k] = k < 4 ? split[k] : 0.0f;
            shadow.pMargins[k] = GetCascadeMargin(static_cast<s32>(k));
            module.cascadeLimits[k].skipLimit = skipLimit;
            shadow.GetRecord(static_cast<s32>(k)).matrixCalcType = (flags & SunShadowQualityFlag::PlainRest) != 0
                                                                       ? ShadowMatrixCalcType::Type0
                                                                       : ShadowMatrixCalcType::Type1;
        }
    }
    shadow.pCascadeNear[shadow.cascadeCount] = farDistance;

    if (refreshTarget == 1) {
        shadow.target.RefreshDescription();
        cascadeCount = 1;
    } else {
        cascadeCount = 3;
    }
}

void SunShadow::SetupCascades(const nn::util::MatrixRowMajor4x3f& cameraView,
                              const nn::util::MatrixRowMajor4x4f& cameraProj) {
    s32 count = cascadeCount > 1 ? cascadeCount : 1;
    const s32 records = static_cast<s32>(recordCount);
    count = count < records ? count : records;
    cascadeCount = count;

    if (records >= 1) {
        const f32 farMargin0 = count == 1 ? 0.0f : pMargins[0];
        SetupShadowCascade(pRecords[0], fitState, cameraView, cameraProj, pCascadeNear[0], pCascadeNear[1] + farMargin0,
                           samePointEpsilon);
        for (s32 k = 1; k < count; ++k) {
            const f32 margin = pMargins[k];
            const f32 farMargin = k == count - 1 ? 0.0f : margin;
            SetupShadowCascade(GetRecord(k), fitState, cameraView, cameraProj, pCascadeNear[k] - margin,
                               pCascadeNear[k + 1] + farMargin, samePointEpsilon);
        }
    }

    switch (boundingCalcType) {
    case ShadowBoundingCalcType::PlanesOnly:
        boxTest = &SunShadow::TestBoxPlanes;
        sphereTest = &SunShadow::TestSpherePlanes;
        break;
    case ShadowBoundingCalcType::Type0:
        boxTest = &SunShadow::TestBoxBounds;
        sphereTest = &SunShadow::TestSphereBounds;
        break;
    case ShadowBoundingCalcType::Type1:
        if (hasLightFit == 1) {
            boxTest = &SunShadow::TestBoxLightFit;
            sphereTest = &SunShadow::TestSphereLightFit;
        } else {
            boxTest = &SunShadow::TestBoxRecordBounds;
            sphereTest = &SunShadow::TestSphereRecordBounds;
        }
        break;
    default:
        boxTest = &SunShadow::TestBoxAll;
        sphereTest = &SunShadow::TestSphereAll;
        break;
    }
}

void RefitShadowCascade(ShadowCascadeRecord& record) {
    if (record.fitType != ShadowFitFlag::Lit) return;
    FitShadowCascade(record, record.cameraView, ShadowMatrixCalcType::Type1, kTexelGridOne, 0.0f, 0.0f);
    const nn::util::Float3 lightDir = ViewForward(record.lightView);
    BuildCascadePlanes(record.planes, record.planesView, record.planesProj, &lightDir, false, -1.0f, 1.0f);
}

void CalcLightViewLookAt(nn::util::MatrixRowMajor4x3f* pOutView,
                         const nn::util::Float3& eye,
                         const nn::util::Float3& dir,
                         const nn::util::Float3& up) {
    const nn::util::Float3 at = {eye.x + dir.x, eye.y + dir.y, eye.z + dir.z};
    LookAt(pOutView, eye, at, up);
}

void CalcCascadeLightBasis(const ShadowCascadeFitState& state,
                           nn::util::MatrixRowMajor4x3f* pOutLightView,
                           nn::util::MatrixRowMajor4x4f* pOutLightProj,
                           const nn::util::MatrixRowMajor4x3f& cameraView) {
    if (pOutLightView != nullptr && (state.fitType & ShadowFitFlag::Lit) != 0) {
        const nn::util::Float3 cameraForward = ViewForward(cameraView);
        const nn::util::Float3 lightDir = ViewForward(state.lightView);
        const nn::util::Float3 eye = ViewEye(state.lightView);
        const nn::util::Float3 up = ChooseUp(lightDir, cameraForward);
        CalcLightViewLookAt(pOutLightView, eye, lightDir, up);
    } else if (pOutLightView != nullptr) {
        *pOutLightView = state.lightView;
    }
    if (pOutLightProj != nullptr) *pOutLightProj = state.lightProj;
}

void CalcCascadeLightBasisFixedUp(const ShadowCascadeFitState& state,
                                  nn::util::MatrixRowMajor4x3f* pOutLightView,
                                  nn::util::MatrixRowMajor4x4f* pOutLightProj,
                                  const nn::util::Float3& up) {
    if (pOutLightView != nullptr && (state.fitType & ShadowFitFlag::Lit) != 0) {
        const nn::util::Float3 lightDir = ViewForward(state.lightView);
        const nn::util::Float3 eye = ViewEye(state.lightView);
        CalcLightViewLookAt(pOutLightView, eye, lightDir, ChooseUp(lightDir, up));
    } else if (pOutLightView != nullptr) {
        *pOutLightView = state.lightView;
    }
    if (pOutLightProj != nullptr) *pOutLightProj = state.lightProj;
}

void BuildCascadePlanes(ShadowCascadePlanes& planes,
                        const nn::util::MatrixRowMajor4x3f& view,
                        const nn::util::MatrixRowMajor4x4f& proj,
                        const nn::util::Float3* pLight,
                        bool extrude,
                        f32 nearZ,
                        f32 farZ) {
    // (a singular matrix leaves its inverse zero)
    nn::util::MatrixRowMajor4x4f invProj = {};
    nn::util::MatrixInverse(&invProj, proj);
    nn::util::MatrixRowMajor4x3f invView = {};
    nn::util::MatrixInverse(&invView, view);

    const nn::util::Float3 ndc[8] = {
        {-1.0f, -1.0f, farZ}, {1.0f, -1.0f, farZ}, {1.0f, -1.0f, nearZ}, {-1.0f, -1.0f, nearZ},
        {-1.0f, 1.0f, farZ},  {1.0f, 1.0f, farZ},  {1.0f, 1.0f, nearZ},  {-1.0f, 1.0f, nearZ},
    };
    nn::util::Float3 corners[8];
    for (s32 k = 0; k < 8; ++k) corners[k] = Transform(invView, ProjectShadowPoint(invProj, ndc[k]));
    const nn::util::Float3 centre = {
        (corners[0].x + corners[6].x) * 0.5f,
        (corners[0].y + corners[6].y) * 0.5f,
        (corners[0].z + corners[6].z) * 0.5f,
    };
    const bool extruded = pLight != nullptr && extrude;

    for (const PlaneFace& face : kPlaneFaces) {
        const nn::util::Float3& a = corners[face.a];
        const nn::util::Float3& b = corners[face.b];
        const nn::util::Float3& c = corners[face.c];
        nn::util::Float3 u = {}, v = {}, n = {};
        nn::util::VectorSubtract(&u, c, a);
        nn::util::VectorNormalize(&u, u);
        nn::util::VectorSubtract(&v, b, a);
        nn::util::VectorNormalize(&v, v);
        nn::util::VectorCross(&n, u, v);
        if (!(nn::util::VectorNormalize(&n, n) > 0.0f) || !IsUnit(n)) continue;

        // The face's plane, turned away from the centre
        f32* pCandidate = PlaneAt(planes, planes.planeCount);
        f32 d = nn::util::VectorDot(n, a);
        SetPlane(pCandidate, n, d);
        if (nn::util::VectorDot(n, centre) > d) {
            n = {-n.x, -n.y, -n.z};
            d = -d;
            SetPlane(pCandidate, n, d);
        }
        if (pLight == nullptr || nn::util::VectorDot(n, *pLight) > kPlaneLightFacing) AddPlane(planes, n, d);
        if (!extruded) continue;

        // The plane through the face's edge parallel to the light: its normal is perpendicular to the light, in the
        // plane of the light and the face normal
        const nn::util::Float3& light = *pLight;
        nn::util::Float3 side = {}, m = {};
        nn::util::VectorCross(&side, light, n);
        nn::util::VectorNormalize(&side, side);
        nn::util::VectorCross(&m, side, light);
        if (!(nn::util::VectorNormalize(&m, m) > 0.0f) || !IsUnit(m)) continue;
        f32* pEdge = PlaneAt(planes, planes.planeCount);
        const f32 da = nn::util::VectorDot(m, a);
        const f32 db = nn::util::VectorDot(m, b);
        f32 e = db > da ? db : da;
        SetPlane(pEdge, m, e);
        const f32 dc = nn::util::VectorDot(m, c);
        if (dc > e) {
            e = dc;
            SetPlane(pEdge, m, e);
        }
        const f32 dd = nn::util::VectorDot(m, corners[face.d]);
        if (dd > e) {
            e = dd;
            SetPlane(pEdge, m, e);
        }
        // Dropped when it cuts the volume
        bool cuts = false;
        for (const nn::util::Float3& corner : corners) cuts = cuts || nn::util::VectorDot(m, corner) > e;
        if (cuts) continue;
        AddPlane(planes, m, e);
    }
}

void AddShadowBodyBoxFaces(ShadowBody& body) {
    AddFace(body, 0, 1, 2, 3);  // near
    AddFace(body, 7, 6, 5, 4);  // far
    AddFace(body, 0, 3, 7, 4);
    AddFace(body, 5, 6, 2, 1);
    AddFace(body, 6, 7, 3, 2);
    AddFace(body, 1, 0, 4, 5);
    const u32 old = body.current % 2;
    body.current = (body.current + 1) % 2;
    body.lists[old].count = 0;
}

void CalcShadowSliceBody(ShadowBody& body,
                         const nn::util::MatrixRowMajor4x3f& cameraView,
                         const nn::util::MatrixRowMajor4x4f& cameraProj,
                         f32 nearDistance,
                         f32 farDistance) {
    const auto& p = cameraProj.m;
    const f32 nearZ = (p[2][3] - p[2][2] * nearDistance) / (p[3][3] - p[3][2] * nearDistance);
    const f32 farZ = (p[2][3] - p[2][2] * farDistance) / (p[3][3] - p[3][2] * farDistance);

    // (a singular matrix leaves its inverse zero)
    nn::util::MatrixRowMajor4x4f invProj = {};
    nn::util::MatrixInverse(&invProj, cameraProj);
    nn::util::MatrixRowMajor4x3f invView = {};
    nn::util::MatrixInverse(&invView, cameraView);

    body.corners[0] = ProjectShadowPoint(invProj, {-1.0f, -1.0f, nearZ});
    body.corners[4] = ProjectShadowPoint(invProj, {-1.0f, -1.0f, farZ});
    body.corners[1] = ProjectShadowPoint(invProj, {1.0f, -1.0f, nearZ});
    body.corners[5] = ProjectShadowPoint(invProj, {1.0f, -1.0f, farZ});
    body.corners[2] = ProjectShadowPoint(invProj, {1.0f, 1.0f, nearZ});
    body.corners[6] = ProjectShadowPoint(invProj, {1.0f, 1.0f, farZ});
    body.corners[3] = ProjectShadowPoint(invProj, {-1.0f, 1.0f, nearZ});
    body.corners[7] = ProjectShadowPoint(invProj, {-1.0f, 1.0f, farZ});

    f32 maxDistanceSquared = 0.0f;
    for (s32 i = 0; i < 8; ++i) {
        for (s32 j = i + 1; j < 8; ++j) {
            const f32 d = DistanceSquared(body.corners[i], body.corners[j]);
            if (maxDistanceSquared < d) maxDistanceSquared = d;
        }
    }
    body.diameter = nn::util::math::sqrt(maxDistanceSquared);

    for (nn::util::Float3& corner : body.corners) corner = Transform(invView, corner);
    AddShadowBodyBoxFaces(body);
}

}  // namespace gsys
