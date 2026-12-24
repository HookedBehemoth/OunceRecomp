// The shadows that are spheres and capsules: drawn into a picture of their own, which then darkens the view.

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace {

constexpr u32 kTargetColorMask = 0xf;
constexpr u32 kColorMaskRgb = 0x7;
constexpr u32 kBlend = 1u << 0;

/// The mask program's variations (the next one: the whole texture B)
enum class MaskVariation : u32 { Onto = 0, Sphere = 2, Capsule = 4 };
/// Its uniform blocks
enum class MaskBlockSlot : u32 { View = 0, Sphere = 1, Capsule = 2 };

void BindBlock(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, MaskBlockSlot slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetUniformBlockLocation(nn::util::ToUnderlying(slot)), 0);
}

}  // namespace

/// The view's own copy of the depth target, and a new color target of the same size (pass_shadow_mask_temp)
void ShadowMaskView::SetUpTargets(agl::DrawHolder& holder, const agl::RenderTargetDepth& depthSource) {
    constexpr u32 kAllDirty = 0x7fffffff;
    constexpr u16 k1dArray = 3;
    const u16 least = depthSource.GetImageDimension() == k1dArray ? depthSource.GetHeight() : 1;
    const agl::record::Size size{static_cast<f32>(nn::util::Max<u16>(depthSource.GetWidth(), 1)), static_cast<f32>(nn::util::Max(depthSource.GetHeight(), least))};
    agl::DynamicTextureDesc desc;
    desc.pName = "shadow_mask_temp";
    desc.format = agl::TextureFormat::R8_G8_B8_A8_Unorm;
    desc.width = static_cast<u32>(size.width);
    desc.height = static_cast<u32>(size.height);
    agl::record::FreeTexture(pTexture);
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::ShadowMask);
    pTexture = &texture;
    buffer.SetRenderTargetColor(0, &colorTarget);
    colorTarget.Show(agl::record::GetShown(texture), colorTarget.level, colorTarget.layer);
    depthSampler.SetFilter(0, 0, depthSampler.desc.mipFilter);

    const auto& source = depthSource;
    depthTarget.texture.Show(source.texture);
    nn::util::CopyMemory(&depthTarget.view, &source.view, sizeof depthTarget.view);
    depthTarget.dirty = kAllDirty;
    depthTarget.layer = source.layer;
    depthTarget.level = source.level;
    depthTarget.flags = source.flags;
    depthTarget.zcullSize = source.zcullSize;
    depthTarget.zcullAlignment = source.zcullAlignment;
    depthTarget.zcullMemory = source.zcullMemory;
    buffer.SetRenderTargetDepth(&depthTarget);
    buffer.SetVirtualSize(size.width, size.height);
    buffer.SetPhysicalArea(0.0f, 0.0f, size.width, size.height);
}

void ShadowMask::DrawShapes(agl::DrawHolder& holder, ShadowMaskView& view) {
    constexpr u8 kBlendSourceColor = 3;
    constexpr u8 kBlendOne = 2;
    constexpr u8 kDepthFunc = 5;
    constexpr u8 kCullFront = 1;

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = !NN_UTIL_HAS_ANY(enabled, ShadowMaskFlag::Reduced);
    state.depthWrite = 0;
    state.depthFunc = kDepthFunc;
    state.cullMode = kCullFront;
    state.colorMask = (state.colorMask & ~kTargetColorMask) | kColorMaskRgb;
    state.flags |= kBlend;
    state.blend[0].srcColor = state.blend[0].srcAlpha = kBlendSourceColor;
    state.blend[0].dstColor = state.blend[0].dstAlpha = kBlendOne;
    agl::record::Apply(state, holder);

    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::ShadowMask);
    const agl::PrimitiveShapeMeshes& meshes = agl::record::GetShapeMeshes();
    const u32 whole = NN_UTIL_HAS_ANY(enabled, ShadowMaskFlag::WholeTextureB) ? 1 : 0;
    for (u32 i = 0; i < static_cast<u32>(nn::util::Max(shapeCount, 0)); ++i) {
        const Shape::Type type = pShapes[i < shapeCapacity ? i : 0u].type;
        if (type != Shape::Type::Sphere && type != Shape::Type::Capsule) continue;
        const bool isSphere = type == Shape::Type::Sphere;
        const agl::VertexArray& vertices = isSphere ? sphereVertices : capsuleVertices;
        agl::record::BindVertexStates(vertices, holder);
        agl::record::BindVertexBuffers(vertices, holder);
        const agl::ShaderProgram& program = *variations.GetVariation(nn::util::ToUnderlying(isSphere ? MaskVariation::Sphere : MaskVariation::Capsule) + whole);
        agl::record::BindProgram(program, holder);
        agl::record::BindTexture(program, holder, 0, view.depthSampler);
        BindBlock(holder, program, view.block, MaskBlockSlot::View);
        BindBlock(holder, program, isSphere ? view.pSpheres[i < view.sphereCapacity ? i : 0u] : view.pCapsules[i < view.capsuleCapacity ? i : 0u],
                  isSphere ? MaskBlockSlot::Sphere : MaskBlockSlot::Capsule);
        const agl::IndexStream& indices = isSphere ? meshes.sphere.levels[1].triangles : meshes.cylinder.triangles[1];
        agl::record::DrawIndices(indices, holder, indices.primitive, 1);
    }
}

void ShadowMask::DrawOntoView(agl::DrawHolder& holder, ShadowMaskView& view) {
    constexpr u8 kBlendZero = 1;
    constexpr u8 kBlendDestinationColor = 9;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = state.depthWrite = 0;
    state.colorMask = (state.colorMask & ~kTargetColorMask) | kColorMaskRgb;
    state.flags |= kBlend;
    state.blend[0].srcColor = state.blend[0].srcAlpha = kBlendDestinationColor;
    state.blend[0].dstColor = state.blend[0].dstAlpha = kBlendZero;
    agl::record::Apply(state, holder);

    const agl::ShaderProgram& program = *agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::ShadowMask).GetVariation(nn::util::ToUnderlying(MaskVariation::Onto));
    agl::record::BindVertexStates(quadVertices, holder);
    agl::record::BindVertexBuffers(quadVertices, holder);
    agl::record::BindProgram(program, holder);
    view.maskSampler.Show(*view.pTexture);
    agl::record::BindTexture(program, holder, 0, view.depthSampler);
    agl::record::BindTexture(program, holder, 1, view.maskSampler);
    BindBlock(holder, program, view.block, MaskBlockSlot::View);
    const auto& indices = agl::record::GetShapeMeshes().quad.triangles;
    agl::record::DrawIndices(indices, holder, indices.primitive, 1);
}

void ShadowMask::Draw(agl::DrawHolder& holder, u32 viewSlot, agl::RenderBuffer& target, const agl::RenderTargetDepth& depth,
                      const agl::TextureData& depthTexture) {
    constexpr u32 kColor0 = 1u << 0;
    if (!NN_UTIL_HAS_ANY(enabled, ShadowMaskFlag::On)) return;
    ShadowMaskView& view = pViews[viewSlot < static_cast<u32>(viewCount) ? viewSlot : 0u];
    view.depthSampler.Show(depthTexture);
    view.SetUpTargets(holder, depth);

    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) {
        for (f32& channel : color) channel = 0.0f;
    }
    values.depth = 1.0f;
    const agl::Viewport viewport = agl::record::MakeViewport(view.buffer);
    agl::record::SetUpTargets(view.buffer, holder, viewport, kColor0, kColor0, values);
    agl::record::SetViewport(viewport, holder, view.buffer);
    DrawShapes(holder, view);
    agl::record::PopTarget(holder);
    agl::record::Barrier(*view.pTexture, holder, {2});

    const agl::Viewport targetViewport = agl::record::MakeViewport(target);
    agl::record::BeginTargets(target, holder, 0);
    agl::record::SetViewport(targetViewport, holder, target);
    DrawOntoView(holder, view);
    agl::record::PopTarget(holder);
    agl::record::Barrier(target, holder, {2});
    agl::record::FreeTexture(view.pTexture);
}

}  // namespace gsys
