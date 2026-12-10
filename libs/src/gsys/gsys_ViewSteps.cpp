#include "gsys/gsys_ViewSteps.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_ViewCamera.h"
#include "nn/util/util_Math.h"

#include <limits>

#include "gsys/gsys_View.h"
#include "nn/util/util_Matrix.h"

namespace gsys {
namespace {

nn::util::Float3 Scale(const nn::util::Float3& v, f32 scale) { return {v.x * scale, v.y * scale, v.z * scale}; }

f32 Length(const nn::util::Float3& v) { return nn::util::math::sqrt(nn::util::math::fma(v.z, v.z, nn::util::math::fma(v.x, v.x, v.y * v.y))); }

/// The unit vector against v, 0 for a very short one
nn::util::Float3 NormalizeNegated(const nn::util::Float3& v) {
    constexpr f32 kMinLength = 9.094947e-14f;
    constexpr f32 kOverflowScale = -3.1298223e-20f;
    const f32 length = Length(v);
    if (length <= kMinLength) return {};
    if (length == std::numeric_limits<f32>::infinity()) {
        const nn::util::Float3 scaled = Scale(v, kOverflowScale);
        return Scale(scaled, 1.0f / Length(scaled));
    }
    return Scale({-v.x, -v.y, -v.z}, 1.0f / length);
}

f32 TransformRow(const f32 (&row)[4], const nn::util::Float3& v) {
    return nn::util::math::fma(row[2], v.z, nn::util::math::fma(row[1], v.y, nn::util::math::fma(row[0], v.x, row[3])));
}

}  // namespace

nn::util::Float3 SunOcclusion::CalcSunPosition(const sead::Frustum& frustum,
                                               const nn::util::Float3& sunDirection) const {
    constexpr f32 kFarPart = 0.9f;
    const nn::util::Float3 lifted = {altitude * 0.0f + sunDirection.x, altitude + sunDirection.y,
                                     altitude * 0.0f + sunDirection.z};
    const nn::util::Float3 toSun = NormalizeNegated(lifted);
    const f32 distance = frustum.farZ * kFarPart;
    const auto& eye = frustum.inverseView.m;
    return {nn::util::math::fma(distance, toSun.x, eye[0][3]), nn::util::math::fma(distance, toSun.y, eye[1][3]),
            nn::util::math::fma(distance, toSun.z, eye[2][3])};
}

void SunOcclusion::UpdateView(u32 viewIndex, const sead::Frustum& frustum, const nn::util::Float3& sunDirection) {
    constexpr s32 Member_Position = 0;
    constexpr f32 kMinW = 1e-5f;
    agl::UniformBlock& block = pViews[viewIndex < viewCount ? viewIndex : 0].positionBlock;
    block.FlipCopy();

    sunPosition = CalcSunPosition(frustum, sunDirection);
    const auto& view = frustum.view.m;
    const auto& projection = frustum.projection.m;
    const nn::util::Float3 inView = {TransformRow(view[0], sunPosition), TransformRow(view[1], sunPosition),
                                     TransformRow(view[2], sunPosition)};
    f32 w = TransformRow(projection[3], inView);
    if (w == 0.0f) w = kMinW;
    const f32 scale = 0.5f / w;

    u8* pData = block.GetMemberData(Member_Position);
    auto& position = *reinterpret_cast<nn::util::Float4*>(pData);
    position.x = nn::util::math::fma(scale, TransformRow(projection[0], inView), 0.5f);
    position.y = nn::util::math::fma(scale, TransformRow(projection[1], inView), 0.5f);
    position.z = nn::util::math::fma(scale, TransformRow(projection[2], inView), 0.5f);
    position.w = nn::util::math::fma(scale, w, 0.5f);
    block.FlushCurrentCopy();
}

void EnvAf8::UpdateView(u32 viewIndex, const sead::Frustum& frustum) {
    constexpr s32 Member_View = 0;
    View& view = pViews[viewIndex < viewCount ? viewIndex : 0];
    view.width = width;
    const f32 floatWidth = static_cast<f32>(width);
    view.height = static_cast<u32>(floatWidth / frustum.aspect);
    const f32 floatHeight = static_cast<f32>(view.height);

    u8* pData = view.block.GetMemberData(Member_View);
    auto& uniform = *reinterpret_cast<Uniform*>(pData);
    uniform.view = frustum.view;
    uniform.projection = frustum.projection;
    uniform.size = {floatWidth, floatHeight};
    uniform.invSize = {1.0f / floatWidth, 1.0f / floatHeight};
    uniform.unk80 = unk120;
    view.block.FlushCurrentCopy();
}

void GpuCullCamera::Update(const CullCameraEvent& event) { Update(event.pCamera->frustum, agl::GetGraphicsDepthMode()); }

void GpuCullCamera::Update(const sead::Frustum& frustum, sead::DepthMode graphicsDepthMode) {
    constexpr s32 Member_Camera = 0;
    const f32 clipMax = static_cast<u32>(graphicsDepthMode) < 2 ? 1.0f : 0.0f;
    uniform.view = frustum.view;
    uniform.projection = frustum.projection;
    uniform.clipMin = graphicsDepthMode != sead::DepthMode::kMinusOneToOne ? 0.0f : -1.0f;
    uniform.invClipRange = 1.0f / (clipMax - uniform.clipMin);
    block.FlipCopy();
    u8* pData = block.GetMemberData(Member_Camera);
    *reinterpret_cast<Uniform*>(pData) = uniform;
    block.FlushCurrentCopy();
}

void EnvItemCamera::Update(u32 blockCopy, const nn::util::MatrixRowMajor4x3f& view,
                           const nn::util::MatrixRowMajor4x4f& projection) {
    constexpr s32 Member_ViewProjection = 0;
    constexpr s32 kRows = 4;
    const nn::util::MatrixRowMajor4x4f viewProjection = CalcViewProjection(view, projection);
    const nn::util::MatrixRowMajor4x3f inverse = InverseAffine(view);
    position = {inverse.m[0][3], inverse.m[1][3], inverse.m[2][3]};

    block.SetCurrentCopy(blockCopy);
    const auto* pRows = reinterpret_cast<const nn::util::Float4*>(viewProjection.m);
    block.WriteMemberVectors(Member_ViewProjection, pRows, kRows);
    block.FlushCurrentCopy();
}

}  // namespace gsys
