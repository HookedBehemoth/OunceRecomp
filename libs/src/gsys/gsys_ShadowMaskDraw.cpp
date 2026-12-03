// The shadows that are spheres and capsules: drawn into a picture of their own, which then darkens the view.
#include <algorithm>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

namespace {

constexpr s32 kProgram_ShadowMask = 141;
constexpr u32 kTargetColorMask = 0xf;
constexpr u32 kColorMaskRgb = 0x7;
constexpr u32 kBlend = 1u << 0;

agl::TextureSamplerData& GetSampler(u8 (&sampler)[0xf8]) { return reinterpret_cast<agl::TextureSamplerData&>(sampler); }

const agl::ShaderProgramVariations& GetVariations() { return *agl::record::GetSystemProgram(kProgram_ShadowMask).pVariations; }

void BindBlock(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block, u32 slot) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

agl::Viewport MakeViewport(const agl::RenderBuffer& buffer) {
    agl::Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + agl::kVirtualTableHeader;
    viewport.bounds = agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(),
                                              *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    return viewport;
}

void EndBuffer(agl::DrawHolder& holder, agl::RenderBuffer& buffer) {
    constexpr usize kEndSlot = 0x28 / 8;
    void* pCode = engine::GetVirtual(&buffer, kEndSlot);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        agl::record::PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, &buffer, &holder);
    }
}

}  // namespace

/// The view's own copy of the depth target, and a new color target of the same size (pass_shadow_mask_temp)
void ShadowMaskView::SetUpTargets(agl::DrawHolder& holder, const agl::RenderTargetDepth& depthSource) {
    constexpr u32 kFormat = 0x1e;
    constexpr u32 kAllDirty = 0x7fffffff;
    constexpr u16 k1dArray = 3;
    const u16 least = depthSource.GetImageDimension() == k1dArray ? depthSource.GetHeight() : 1;
    const agl::record::Size size{static_cast<f32>(std::max<u16>(depthSource.GetWidth(), 1)), static_cast<f32>(std::max(depthSource.GetHeight(), least))};
    agl::DynamicTextureDesc desc;
    desc.pName = "shadow_mask_temp";
    desc.format = kFormat;
    desc.width = static_cast<u32>(size.width);
    desc.height = static_cast<u32>(size.height);
    agl::record::FreeTexture(pTexture);
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::ShadowMask);
    pTexture = &texture;
    buffer.SetRenderTargetColor(0, &reinterpret_cast<agl::RenderTargetColor&>(colorTarget));
    colorTarget.Show(agl::record::GetShown(texture), colorTarget.level, colorTarget.layer);
    reinterpret_cast<ShadowTextureSampler&>(depthSampler).SetFilter(0, 0, reinterpret_cast<ShadowTextureSampler&>(depthSampler).mipFilter);

    const auto& source = reinterpret_cast<const agl::TargetData&>(depthSource);
    depthTarget.texture.Show(source.texture);
    nn::util::CopyMemory(depthTarget.view, source.view, sizeof depthTarget.view);
    depthTarget.dirty = kAllDirty;
    depthTarget.layer = source.layer;
    depthTarget.level = source.level;
    depthTarget.flags = source.flags;
    depthTarget.zcullSize = source.zcullSize;
    depthTarget.zcullAlignment = source.zcullAlignment;
    depthTarget.zcullMemory = source.zcullMemory;
    buffer.SetRenderTargetDepth(&reinterpret_cast<agl::RenderTargetDepth&>(depthTarget));
    buffer.SetVirtualSize(size.width, size.height);
    buffer.SetPhysicalArea(0.0f, 0.0f, size.width, size.height);
}

void ShadowMask::DrawShapes(agl::DrawHolder& holder, ShadowMaskView& view) {
    constexpr u32 kVariation_Sphere = 2;
    constexpr u32 kVariation_Capsule = 4;
    constexpr u32 kSlot_View = 0;
    constexpr u32 kSlot_Sphere = 1;
    constexpr u32 kSlot_Capsule = 2;
    constexpr u8 kBlendSourceColor = 3;
    constexpr u8 kBlendOne = 2;
    constexpr u8 kDepthFunc = 5;
    constexpr u8 kCullFront = 1;

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = (enabled & Flag_Reduced) == 0;
    state.depthWrite = 0;
    state.depthFunc = kDepthFunc;
    state.cullMode = kCullFront;
    state.colorMask = (state.colorMask & ~kTargetColorMask) | kColorMaskRgb;
    state.flags |= kBlend;
    state.blend[0].srcColor = state.blend[0].srcAlpha = kBlendSourceColor;
    state.blend[0].dstColor = state.blend[0].dstAlpha = kBlendOne;
    agl::record::Apply(holder, state);

    const agl::ShaderProgramVariations& variations = GetVariations();
    const agl::PrimitiveShapeMeshes& meshes = agl::record::GetShapeMeshes();
    const u32 whole = (enabled & Flag_WholeTextureB) != 0 ? 1 : 0;
    for (u32 i = 0; i < static_cast<u32>(std::max(shapeCount, 0)); ++i) {
        const s32 type = pShapes[i < shapeCapacity ? i : 0u].type;
        if (type != Shape::Type_Sphere && type != Shape::Type_Capsule) continue;
        const bool isSphere = type == Shape::Type_Sphere;
        const agl::VertexArray& vertices = isSphere ? sphereVertices : capsuleVertices;
        agl::record::BindVertexStates(holder, vertices);
        agl::record::BindVertexBuffers(holder, vertices);
        const agl::ShaderProgram& program = *variations.GetVariation((isSphere ? kVariation_Sphere : kVariation_Capsule) + whole);
        agl::record::BindProgram(holder, program);
        agl::record::BindTexture(holder, program, 0, reinterpret_cast<agl::TextureSampler&>(view.depthSampler));
        BindBlock(holder, program, view.block, kSlot_View);
        BindBlock(holder, program, isSphere ? view.pSpheres[i < view.sphereCapacity ? i : 0u] : view.pCapsules[i < view.capsuleCapacity ? i : 0u],
                  isSphere ? kSlot_Sphere : kSlot_Capsule);
        const agl::IndexStream& indices = isSphere ? meshes.unk1718 : meshes.cylinders[1];
        agl::record::DrawIndices(holder, indices, indices.primitive, 1);
    }
}

void ShadowMask::DrawOntoView(agl::DrawHolder& holder, ShadowMaskView& view) {
    constexpr u32 kSlot_View = 0;
    constexpr u8 kBlendZero = 1;
    constexpr u8 kBlendDestinationColor = 9;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = state.depthWrite = 0;
    state.colorMask = (state.colorMask & ~kTargetColorMask) | kColorMaskRgb;
    state.flags |= kBlend;
    state.blend[0].srcColor = state.blend[0].srcAlpha = kBlendDestinationColor;
    state.blend[0].dstColor = state.blend[0].dstAlpha = kBlendZero;
    agl::record::Apply(holder, state);

    const agl::ShaderProgram& program = *GetVariations().GetVariation(0);
    agl::record::BindVertexStates(holder, quadVertices);
    agl::record::BindVertexBuffers(holder, quadVertices);
    agl::record::BindProgram(holder, program);
    GetSampler(view.maskSampler).Show(*static_cast<const agl::RegisteredTextureData*>(view.pTexture));
    agl::record::BindTexture(holder, program, 0, reinterpret_cast<agl::TextureSampler&>(view.depthSampler));
    agl::record::BindTexture(holder, program, 1, reinterpret_cast<agl::TextureSampler&>(view.maskSampler));
    BindBlock(holder, program, view.block, kSlot_View);
    const auto& indices = reinterpret_cast<const agl::IndexStream&>(agl::record::GetShapeMeshes().sphere);
    agl::record::DrawIndices(holder, indices, indices.primitive, 1);
}

void ShadowMask::Draw(agl::DrawHolder& holder, u32 viewSlot, agl::RenderBuffer& target, const agl::RenderTargetDepth& depth,
                      const agl::RegisteredTextureData& depthTexture) {
    constexpr u32 kColor0 = 1u << 0;
    if ((enabled & Flag_On) == 0) return;
    ShadowMaskView& view = pViews[viewSlot < static_cast<u32>(viewCount) ? viewSlot : 0u];
    GetSampler(view.depthSampler).Show(depthTexture);
    view.SetUpTargets(holder, depth);

    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) {
        for (f32& channel : color) channel = 0.0f;
    }
    values.depth = 1.0f;
    const agl::Viewport viewport = MakeViewport(view.buffer);
    agl::record::SetUpTargets(holder, view.buffer, viewport, kColor0, kColor0, values);
    agl::record::SetViewport(holder, viewport, view.buffer);
    DrawShapes(holder, view);
    agl::record::PopTarget(holder);
    agl::record::Barrier(holder, *static_cast<const agl::record::BarrierTarget*>(view.pTexture), {2});

    const agl::Viewport targetViewport = MakeViewport(target);
    agl::record::BeginTargets(holder, target, 0);
    agl::record::SetViewport(holder, targetViewport, target);
    DrawOntoView(holder, view);
    EndBuffer(holder, target);
    agl::record::Barrier(holder, target, {2});
    agl::record::FreeTexture(view.pTexture);
}

}  // namespace gsys
