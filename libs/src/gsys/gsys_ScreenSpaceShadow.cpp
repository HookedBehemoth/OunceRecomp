#include "gsys/gsys_ScreenSpaceShadow.h"

#include <algorithm>

namespace gsys {

namespace {

/// A light w this close to 0 is taken as it: the place on the screen is then this far out
constexpr f32 kMinLightW = 2.0e-6f;
constexpr f32 kMaxScreenScale = 250000.0f;

/// A direction through a view matrix: its row `row`
f32 TransformDirection(const nn::util::MatrixRowMajor4x3f& matrix, s32 row, const nn::util::Float3& v) {
    return matrix.m[row][0] * v.x + matrix.m[row][1] * v.y + matrix.m[row][2] * v.z;
}

/// The depth buffer's value at a distance from the camera
f32 DistanceToDepth(const sead::Frustum& camera, f32 distance) {
    const auto& projection = camera.projection.m;
    return (projection[2][3] - projection[2][2] * distance) * 0.5f / distance + 0.5f;
}

/// What a clip position is multiplied by to come into 0 .. 1 (before the 0.5)
f32 GetScreenScale(f32 w) {
    if (w > -kMinLightW && w < 0.0f) return -kMaxScreenScale;
    if (w >= 0.0f && w < kMinLightW) return kMaxScreenScale;
    return 0.5f / w;
}

}  // namespace

void ScreenSpaceShadow::WriteContext(const nn::util::Float3& lightDirection, const sead::Frustum& camera) {
    const f32 nearZ = camera.nearZ;
    const f32 farZ = camera.farZ;
    const f32 range = farZ - nearZ;
    const f32 invRange = 1.0f / range;

    contextBlock.FlipCopy();
    auto& context = *reinterpret_cast<ScreenSpaceShadowContext*>(contextBlock.GetCpuAddress() +
                                                                 contextBlock.GetLayout()->pMembers[0].offset);
    context.lightDirection.x = -(TransformDirection(camera.view, 0, lightDirection) * 0.5f) * camera.projection.m[0][0];
    context.lightDirection.y = -(TransformDirection(camera.view, 1, lightDirection) * 0.5f) * camera.projection.m[1][1];
    context.lightDirection.z = -TransformDirection(camera.view, 2, lightDirection);
    context.nearZ = nearZ;
    context.projectionOffset = camera.offset;
    context.nearOverRange = invRange * nearZ;
    context.oneMinusNearOverFar = 1.0f - nearZ / farZ;
    context.range = range;
    context.invRange = invRange;
    context.projection22 = camera.projection.m[2][2];
    context.projection23 = camera.projection.m[2][3];
    context.stepCount = stepCount;
    context.nearDepth = DistanceToDepth(camera, std::min(std::max(nearDistance, nearZ), farZ));
    context.farDepth = DistanceToDepth(camera, std::min(std::max(farDistance, nearZ), farZ));
    context.unk3C = unk328;
    context.unk40 = unk324;
    contextBlock.FlushCurrentCopy();
}

void ScreenSpaceShadow::UpdateLightScreen(const nn::util::Float3& lightDirection, const sead::Frustum& camera) {
    // The light's clip position: where the light comes from, endlessly far away
    const nn::util::Float3 inView = {TransformDirection(camera.view, 0, lightDirection),
                                     TransformDirection(camera.view, 1, lightDirection),
                                     TransformDirection(camera.view, 2, lightDirection)};
    f32 clip[4];
    for (s32 row = 0; row < 4; ++row) {
        const auto& p = camera.projection.m[row];
        clip[row] = -(p[0] * inView.x + p[1] * inView.y + p[2] * inView.z);
    }
    const f32 w = clip[3];
    const f32 scale = GetScreenScale(w);
    lightScreen.x = clip[0] * scale + 0.5f;
    lightScreen.y = -clip[1] * scale + 0.5f;
    lightSign = w > 0.0f ? 1.0f : -1.0f;
    lightDepth = w == 0.0f ? 0.5f : clip[2] * 0.5f / w + 0.5f;
}

void ScreenSpaceShadow::UpdateView(const nn::util::Float3& lightDirection, const sead::Frustum& camera) {
    if ((flags & Flag_Enabled) == 0) return;
    WriteContext(lightDirection, camera);
    UpdateLightScreen(lightDirection, camera);
}

ScreenSpaceShadowSize ScreenSpaceShadow::GetSizeBlock(u32 width, u32 height) const {
    const f32 widthF = static_cast<f32>(width);
    const f32 heightF = static_cast<f32>(height);
    ScreenSpaceShadowSize size;
    size.width = width;
    size.height = height;
    size.invSize = {1.0f / widthF, 1.0f / heightF};
    size.lightPixel = {lightScreen.x * widthF, lightScreen.y * heightF};
    size.lightDepth = lightDepth;
    size.lightSign = lightSign;
    size.stepLength = rayLength * heightF / static_cast<f32>(stepCount);
    return size;
}

}  // namespace gsys
