#include "gsys/gsys_ScreenSpaceShadow.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

constexpr u32 kOcclusionTextureOption = 2;

/// A light w this close to 0 is taken as it: the place on the screen is then this far out
constexpr f32 kMinLightW = 2.0e-6f;
constexpr f32 kMaxScreenScale = 250000.0f;

/// A direction through a view matrix: its row `row`
f32 TransformDirection(const nn::util::MatrixRowMajor4x3f& matrix, s32 row, const nn::util::Float3& v) {
    return nn::util::math::fma(matrix.m[row][1], v.y, nn::util::math::fma(matrix.m[row][2], v.z, matrix.m[row][0] * v.x));
}

/// The depth buffer's value at a distance from the camera
f32 DistanceToDepth(const sead::Frustum& camera, f32 distance) {
    const auto& projection = camera.projection.m;
    return nn::util::math::fma(-distance, projection[2][2], projection[2][3]) * 0.5f / distance + 0.5f;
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
    context.nearDepth = DistanceToDepth(camera, nn::util::Min(nn::util::Max(nearDistance, nearZ), farZ));
    context.farDepth = DistanceToDepth(camera, nn::util::Min(nn::util::Max(farDistance, nearZ), farZ));
    context.bias = bias;
    context.thickness = thickness;
    contextBlock.FlushCurrentCopy();
}

void ScreenSpaceShadow::UpdateLightScreen(const nn::util::Float3& lightDirection, const sead::Frustum& camera) {
    // The light's clip position: where the light comes from, endlessly far away
    const nn::util::MatrixRowMajor4x4f viewProjection = nn::util::MatrixMultiply(camera.projection, camera.view);
    f32 clip[4];
    for (s32 row = 0; row < 4; ++row) {
        const auto& m = viewProjection.m[row];
        const f32 product = nn::util::math::fma(lightDirection.z, m[2], nn::util::math::fma(lightDirection.y, m[1], lightDirection.x * m[0]));
        clip[row] = 0.0f - product;
    }
    const f32 w = clip[3];
    const f32 scale = GetScreenScale(w);
    lightScreen.x = nn::util::math::fma(scale, clip[0], 0.5f);
    lightScreen.y = nn::util::math::fma(scale, -clip[1], 0.5f);
    lightSign = w > 0.0f ? 1.0f : -1.0f;
    lightDepth = w == 0.0f ? 0.5f : clip[2] * 0.5f / w + 0.5f;
}

void ScreenSpaceShadow::UpdateView(const nn::util::Float3& lightDirection, const sead::Frustum& camera) {
    if (!NN_UTIL_HAS_ANY(flags, ScreenSpaceShadowFlag::Enabled)) return;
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

void ScreenSpaceShadow::AllocateTexture(agl::DrawHolder& holder, u32 width, u32 height) {
    if (!NN_UTIL_HAS_ANY(flags, ScreenSpaceShadowFlag::Enabled)) return;
    agl::DynamicTextureDesc desc;
    desc.pName = "ScreenSpaceShadow";
    desc.format = agl::TextureFormat::R8_Unorm;
    desc.width = width;
    desc.height = height;
    desc.unk30 = kOcclusionTextureOption;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::ScreenSpaceShadow);
    pTexture = &texture;
    sampler.Show(texture);
    target.Show(texture, target.level, target.layer);
    const auto widthF = static_cast<f32>(width);
    const auto heightF = static_cast<f32>(height);
    buffer.SetVirtualSize(widthF, heightF);
    buffer.SetPhysicalArea(0.0f, 0.0f, widthF, heightF);
    buffer.SetRenderTargetColor(0, &target);
}

void ScreenSpaceShadow::Dispatch(agl::DrawHolder& holder, void* pDepth) {
    constexpr u8 kNearest = 0;
    constexpr u8 kClampToBorder = 5;
    constexpr u32 kGroupWidth = 16, kGroupHeight = 8;
    /// (the rest of the piece of the ring is unused)
    struct SizePiece {
        ScreenSpaceShadowSize size;
        u32 unused[3] = {};
    };
    static_assert(sizeof(SizePiece) == 0x30);
    if (!NN_UTIL_HAS_ANY(flags, ScreenSpaceShadowFlag::Enabled)) return;
    const agl::DynamicTexture& texture = *static_cast<const agl::DynamicTexture*>(pTexture);
    const u32 width = texture.GetWidth();
    const u32 height = texture.GetHeight();
    const agl::ShaderProgram& program = *pProgram;
    agl::record::BindProgram(program, holder);
    {
        agl::record::Sampler depth(true);
        agl::SamplerDesc& desc = depth.Get().desc;
        desc.magFilter = desc.minFilter = desc.mipFilter = kNearest;
        for (u8& wrap : desc.wrap) wrap = kClampToBorder;
        for (f32& channel : desc.borderColor) channel = 1.0f;
        depth.Set(pDepth);
        depth.Bind(holder, program, 0);
    }
    {
        agl::record::Image image(texture);
        agl::record::BindImage(holder, program, image.Get());
    }
    const SizePiece piece{GetSizeBlock(width, height)};
    agl::UniformBlock& sizeBlock = agl::GetUniformRing().Allocate(&piece, sizeof(piece));
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(sizeBlock, holder, program.GetUniformBlockLocation(1), 0);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(contextBlock, holder, program.pUniformLocations[0].location, 0);
    nn::gfx::CommandBuffer(holder.pCommands).Dispatch(static_cast<s32>((width + kGroupWidth - 1) / kGroupWidth),
                                                 static_cast<s32>((height + kGroupHeight - 1) / kGroupHeight), 1);
}

}  // namespace gsys
