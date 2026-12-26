// The occlusion depth buffer's cameras

#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_Math.h"

namespace agl {

namespace {

nn::util::Float3 CalcEye(const nn::util::MatrixRowMajor4x3f& view) {
    const auto& m = view.m;
    return {-(m[0][3] * m[0][0] + m[1][3] * m[1][0] + m[2][3] * m[2][0]),
            -(m[0][3] * m[0][1] + m[1][3] * m[1][1] + m[2][3] * m[2][1]),
            -(m[0][3] * m[0][2] + m[1][3] * m[1][2] + m[2][3] * m[2][2])};
}

f32 Length(f32 x, f32 y, f32 z) { return nn::util::math::sqrt(x * x + y * y + z * z); }

/// The angle between two views' depth axes
f32 CalcTurn(const nn::util::MatrixRowMajor4x3f& a, const nn::util::MatrixRowMajor4x3f& b) {
    const f32* p = a.m[2];
    const f32* q = b.m[2];
    const f32 x = p[2] * q[1] - p[1] * q[2];
    const f32 y = p[0] * q[2] - p[2] * q[0];
    const f32 z = p[1] * q[0] - p[0] * q[1];
    return nn::util::math::atan2(Length(x, y, z), p[0] * q[0] + p[1] * q[1] + p[2] * q[2]);
}

f32 InvertPositive(f32 x) { return x > 0.0f ? 1.0f / x : 1.0f; }

nn::util::Float4 ExtendCorner(const nn::util::Float3& corner) { return {corner.x, corner.y, corner.z, 0.0f}; }

}  // namespace

void DepthGridView::Set(const sead::Frustum& frustum) {
    const f32 invNear = InvertPositive(frustum.nearZ);
    const f32 invFar = InvertPositive(frustum.farZ);
    const bool isReversed = NN_UTIL_HAS_ANY(frustum.flags, sead::FrustumFlag::ProjectionSign);
    nearZ = frustum.nearZ;
    farZ = frustum.farZ;
    aspect = frustum.aspect;
    range = farZ - nearZ;
    invRange = InvertPositive(range);
    oneMinusNearDivFar = 1.0f - nearZ * invFar;
    offset = frustum.offset;
    nearDivRange = invRange * nearZ;
    rangeDivFar = range * invFar;
    rangeDivNear = range * invNear;
    invOneMinusNearDivFar = 1.0f / oneMinusNearDivFar;
    tanHalfFovx = frustum.tanHalfFovy * frustum.aspect;
    tanHalfFovy = frustum.tanHalfFovy;
    invTanHalfFovx = 1.0f / tanHalfFovx;
    invTanHalfFovy = 1.0f / tanHalfFovy;
    fovy = frustum.fovy;
    view = frustum.view;
    inverseView = frustum.inverseView;
    projection = frustum.projection;
    inverseProjection = frustum.inverseProjection;
    screenToViewScale = {tanHalfFovx * -2.0f, tanHalfFovy * 2.0f};
    screenToViewOffset = {tanHalfFovx - projection.m[0][2] * tanHalfFovx, tanHalfFovy - projection.m[1][2] * tanHalfFovy};
    for (s32 i = 0; i < 4; ++i) {
        nearCorners[i] = ExtendCorner(frustum.nearCorners[i]);
        farCorners[i] = ExtendCorner(frustum.farCorners[i]);
        sidePlanes[i] = frustum.sidePlanes[i];
    }
    const f32 lowDepth = frustum.depthRangeZeroToOne != 0 ? 0.0f : -1.0f;
    const f32 highDepth = frustum.depthRangeZeroToOne > 1 ? 0.0f : 1.0f;
    depthSign = isReversed ? -1.0f : 1.0f;
    ndcNearValue = isReversed ? highDepth : lowDepth;
    ndcFarValue = isReversed ? lowDepth : highDepth;
    viewZCoeffX = isReversed ? nearZ : farZ;
    viewZCoeffY = isReversed ? range : -range;
    depthNearDistance = isReversed ? farZ : nearZ;
    depthScale = invRange * (isReversed ? -nearZ : farZ);
    nearTimesFar = nearZ * farZ;
}

DepthBufferEx::CameraDifference DepthBufferEx::CompareCamera(const nn::util::MatrixRowMajor4x3f& view, f32 fovy) const {
    const nn::util::Float3 eye = CalcEye(view);
    const nn::util::Float3 lastEye = CalcEye(camera.view);
    return {Length(eye.x - lastEye.x, eye.y - lastEye.y, eye.z - lastEye.z), CalcTurn(view, camera.view),
            nn::util::math::abs(fovy - camera.fovy)};
}

DepthBufferEx::CameraChange DepthBufferEx::TestCamera(const CameraDifference& difference, f32 newLimitScale) const {
    CameraChange change = CameraChange::None;
    if (difference.fovyChanged > newLimitScale * fovyLimit) change = change | CameraChange::Fovy;
    if (difference.moved > newLimitScale * moveLimit) change = change | CameraChange::Moved;
    if (difference.turned > newLimitScale * turnLimit) change = change | CameraChange::Turned;
    if (NN_UTIL_HAS_ANY(flags08, Flag::Cut) || NN_UTIL_HAS_ANY(flags0c, Setting::AlwaysCut)) change = change | CameraChange::Cut;
    return NN_UTIL_HAS_ANY(flags0c, Setting::NeverCut) ? CameraChange::None : change;
}

void DepthBufferEx::SetCamera(f32 newLimitScale, const sead::Frustum& frustum) {
    if (NN_UTIL_HAS_ANY(frustum.flags, sead::FrustumFlag::Perspective)) {
        flags08 = flags08 & ~Flag::Orthographic;
    } else {
        flags08 = flags08 | Flag::Orthographic;
    }
    cameraDifference = CompareCamera(frustum.view, frustum.fovy);
    cameraChange = TestCamera(cameraDifference, newLimitScale);
    if (cameraChange != CameraChange::None && NN_UTIL_HAS_ANY(flags08, Flag::ReadDepthGrid)) {
        frame = 0;
        flags08 = flags08 & ~Flag::Cut;
        flags10 = flags10 & ~ReadFlag::GridValid;
    }
    frameView = frustum.view;
    frameProjection = frustum.projection;
    flags10 = flags10 & ~ReadFlag::Unk345;
    const u64 vtable = camera.engineVtable;
    camera = frustum;
    camera.engineVtable = vtable;
    cameraView.Set(camera);
    limitScale = newLimitScale;
}

void DepthBufferEx::BeginFrame(const nn::util::MatrixRowMajor4x3f& view,
                               const nn::util::MatrixRowMajor4x4f& projection) {
    frameView = view;
    frameProjection = projection;
    flags10 = flags10 & ~ReadFlag::Unk345;
    viewBlock.FlipCopy();
    lastInverseViews[previousSlot] = cameraView.inverseView;
    previousSlot = currentSlot;
    currentSlot = static_cast<u8>(1 - currentSlot);
}

}  // namespace agl
