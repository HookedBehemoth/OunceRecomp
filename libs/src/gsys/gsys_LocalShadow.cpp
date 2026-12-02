#include "gsys/gsys_LocalShadow.h"

#include <cmath>

#include "nn/util/util_Matrix.h"

namespace gsys {

namespace {

/// The texture bias of the shadow matrix by the global depth mode: depth -1..1 (mode 0) or 0..1 (mode 1) to the
/// map's 0..1 with y flipped; the identity for the others.
constexpr nn::util::MatrixRowMajor4x4f kBiasDepthMode0 = {{
    {0.5f, 0.0f, 0.0f, 0.5f}, {0.0f, -0.5f, 0.0f, 0.5f}, {0.0f, 0.0f, 0.5f, 0.5f}, {0.0f, 0.0f, 0.0f, 1.0f}}};
constexpr nn::util::MatrixRowMajor4x4f kBiasDepthMode1 = {{
    {0.5f, 0.0f, 0.0f, 0.5f}, {0.0f, -0.5f, 0.0f, 0.5f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}}};
constexpr nn::util::MatrixRowMajor4x4f kBiasIdentity = {{
    {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}}};

/// The up vector is z unless the direction is (nearly) along z: then y.
constexpr f32 kUpParallelLimit = 0.01f;

/// The box's corner k (bit 0: x max, bit 1: y max, bit 2: z max)
nn::util::Float3 BoxCorner(const sead::BoundBox3f& box, s32 k) {
    return {(k & 1) != 0 ? box.max.x : box.min.x, (k & 2) != 0 ? box.max.y : box.min.y,
            (k & 4) != 0 ? box.max.z : box.min.z};
}

}  // namespace

void LightCamera::UpdateMatrix() {
    nn::util::MatrixLookAtRightHanded(&view, eyeD, atD, up);
}

bool LocalShadowLight::UpdateBox() {
    const sead::BoundBox3f& bounds = casterBounds;
    if (bounds.min.x > bounds.max.x || bounds.min.y > bounds.max.y || bounds.min.z > bounds.max.z) return false;
    if (bounds.min.x == bounds.max.x || bounds.min.y == bounds.max.y || bounds.min.z == bounds.max.z) return false;
    if ((flags & (LocalLightFlag::kNoBox4 | LocalLightFlag::kNoBox9)) != 0) return false;
    if ((flags & LocalLightFlag::kEnabled) == 0) return false;
    flags |= LocalLightFlag::kBoxUpdated;

    const nn::util::Float3 center = {(bounds.max.x + bounds.min.x) * 0.5f, (bounds.max.y + bounds.min.y) * 0.5f,
                                     (bounds.max.z + bounds.min.z) * 0.5f};
    const nn::util::Float3 half = {((bounds.max.x - bounds.min.x) + boxPad.x) * 0.5f,
                                   ((bounds.max.y - bounds.min.y) + boxPad.y) * 0.5f,
                                   ((bounds.max.z - bounds.min.z) + boxPad.z) * 0.5f};
    box.min = {center.x - half.x, center.y - half.y, center.z - half.z};
    box.max = {half.x + center.x, half.y + center.y, half.z + center.z};
    if ((flags & LocalLightFlag::kBox14) != 0) flags |= LocalLightFlag::kBox15;
        return true;
}

void LocalShadowLight::UpdateCamera(s32 globalDepthMode, const nn::util::MatrixRowMajor4x3f& fallbackInverse) {
    // The eye at the box's centre (the corners' mean), looking along the direction
    cameraBox = box;
    nn::util::Float3 eye = {0.0f, 0.0f, 0.0f};
    for (s32 k = 0; k < 8; k++) {
        const nn::util::Float3 corner = BoxCorner(cameraBox, k);
        eye.x += corner.x, eye.y += corner.y, eye.z += corner.z;
    }
    eye = {eye.x * 0.125f, eye.y * 0.125f, eye.z * 0.125f};
    camera.eye = eye;
    camera.eyeD = {eye.x, eye.y, eye.z};
    camera.at = {eye.x + direction.x, eye.y + direction.y, eye.z + direction.z};
    camera.atD = {camera.at.x, camera.at.y, camera.at.z};
    // (direction x z: any component past the limit and z is up)
    const nn::util::Float3 across = {direction.y - direction.z * 0.0f, direction.z * 0.0f - direction.x,
                                     direction.x * 0.0f - direction.y * 0.0f};
    const bool upZ = std::fabs(across.x) > kUpParallelLimit || std::fabs(across.y) > kUpParallelLimit ||
                     std::fabs(across.z) > kUpParallelLimit;
    camera.up = upZ ? nn::util::Float3{0.0f, 0.0f, 1.0f} : nn::util::Float3{0.0f, 1.0f, 0.0f};
    camera.UpdateMatrix();

    // The box's view-space bounds; the projection on them, its depth at least minDepth
    const nn::util::MatrixRowMajor4x3f& view = camera.view;
    sead::BoundBox3f bounds;
    bounds.SetUndef();
    for (s32 k = 0; k < 8; k++) {
        nn::util::Float3 p;
        nn::util::VectorTransform(&p, BoxCorner(cameraBox, k), view);
        if (p.x > bounds.max.x) bounds.max.x = p.x;
        if (p.y > bounds.max.y) bounds.max.y = p.y;
        if (p.z > bounds.max.z) bounds.max.z = p.z;
        if (p.x < bounds.min.x) bounds.min.x = p.x;
        if (p.y < bounds.min.y) bounds.min.y = p.y;
        if (p.z < bounds.min.z) bounds.min.z = p.z;
    }
    const f32 extent = bounds.max.z - bounds.min.z;
    const f32 farZ = (extent < minDepth ? minDepth - extent : 0.0f) + bounds.max.z;
    projection.Set(bounds.min.z, farZ, bounds.max.y, bounds.min.y, bounds.min.x, bounds.max.x);
    const nn::util::MatrixRowMajor4x4f& proj = projection.GetProjectionMatrix(globalDepthMode);

    // The shadow matrix: the texture bias x P x V
    const nn::util::MatrixRowMajor4x4f& bias =
        globalDepthMode == 0 ? kBiasDepthMode0 : globalDepthMode == 1 ? kBiasDepthMode1 : kBiasIdentity;
    nn::util::MatrixRowMajor4x4f projView;
    nn::util::MatrixMultiply(&projView, proj, view);
    nn::util::MatrixMultiply(&shadowMatrix, bias, projView);

    // The box matrix: V's inverse on the projection's volume (2 right x 2 top x (far - near), its near face at the
    // eye's near distance)
    nn::util::MatrixRowMajor4x3f inverse = fallbackInverse;
    nn::util::MatrixInverse(&inverse, view);
    const f32 depth = std::fabs(projection.GetFar() - projection.GetNear());
    const f32 nearZ = projection.GetNear();
    const f32 centerZ = (std::fabs(nearZ) * -2.0f + depth) * -0.5f;
    const nn::util::MatrixRowMajor4x3f volume = {{
        {std::fabs(projection.GetRight() + projection.GetRight()), 0.0f, 0.0f, 0.0f},
        {0.0f, std::fabs(projection.GetTop() + projection.GetTop()), 0.0f, 0.0f},
        {0.0f, 0.0f, depth, centerZ},
    }};
    nn::util::MatrixMultiply(&boxMatrix, inverse, volume);

    // The box matrix's unit cube, world bounds
    boxWorld.SetUndef();
    for (s32 k = 0; k < 8; k++) {
        const nn::util::Float3 corner = {(k & 1) != 0 ? 0.5f : -0.5f, (k & 2) != 0 ? 0.5f : -0.5f,
                                         (k & 4) != 0 ? 0.5f : -0.5f};
        nn::util::Float3 p;
        nn::util::VectorTransform(&p, corner, boxMatrix);
        if (boxWorld.min.x > p.x) boxWorld.min.x = p.x;
        if (boxWorld.min.y > p.y) boxWorld.min.y = p.y;
        if (boxWorld.min.z > p.z) boxWorld.min.z = p.z;
        if (boxWorld.max.x < p.x) boxWorld.max.x = p.x;
        if (boxWorld.max.y < p.y) boxWorld.max.y = p.y;
        if (boxWorld.max.z < p.z) boxWorld.max.z = p.z;
    }
}

}  // namespace gsys
