// The lens flares: how much of each light can be seen, and the shapes drawn over the picture.
#include "gsys/gsys_LensFlare.h"

#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneDispatch.h"

namespace gsys {

namespace {

constexpr s32 kProgram_Occlusion = 136;
constexpr s32 kProgram_Flare = 137;

const agl::ShaderProgramVariations& GetVariations(s32 index) {
    struct Programs {
        u8 reserved00[0x10] = {};
        const agl::ShaderProgram* const* ppPrograms = nullptr;   // +0x10
    };
    return *(*static_cast<const Programs* const*>(engine::GetAddresses().pAglPrograms))->ppPrograms[index]->pVariations;
}

agl::TextureSampler& AsSampler(agl::TextureSamplerData& sampler) { return reinterpret_cast<agl::TextureSampler&>(sampler); }

void BindBlock(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(0), 0);
}

void EndBuffer(agl::DrawHolder& holder, agl::RenderBuffer& buffer) {
    constexpr u32 kRenderBufferEnd = 0x28 / 8;
    void* pCode = engine::GetVirtual(&buffer, kRenderBufferEnd);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        agl::record::PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, &buffer, &holder);
    }
}

}  // namespace

void LensFlareOcclusion::Draw(agl::DrawHolder& holder, u32 viewIndex, agl::RenderTarget& depthTarget) {
    if ((flags & Flag_On) == 0) return;
    constexpr u32 kTargetWrites = 1;
    View& view = GetView(viewIndex);
    const agl::RegisteredTextureData& depth = agl::record::GetShown(depthTarget);
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(depth.memory), {kTargetWrites});

    const u32 targets = (flags & Flag_TwoTargets) != 0 ? 3u : 1u;
    agl::record::SetUpTargets(holder, view.buffer, view.viewport, targets, targets,
                              *static_cast<const agl::RenderBufferClearValues*>(engine::GetAddresses().pDefaultClearValues));
    agl::record::Apply(holder, state);

    // outside of the picture nothing is hidden: the border is the far end of the depth
    view.depth.Show(depth);
    f32 border = (view.flags & View::Flag_DepthIsReversed) != 0 ? 0.0f : 1.0f;
    if ((flags & Flag_OtherBorder) != 0) border = 1.0f - border;
    constexpr u32 kDirty_Border = 1u << 5;
    view.depth.dirty |= kDirty_Border;
    for (f32& value : view.depth.desc.borderColor) value = border;

    agl::record::SetViewport(holder, view.viewport, view.buffer);
    const agl::ShaderProgram& program = *GetVariations(kProgram_Occlusion).GetVariation(flags >> 2 & 3u);
    agl::record::BindProgram(holder, program);
    BindBlock(holder, program, view.block);
    agl::record::BindTexture(holder, program, 0, AsSampler(view.depth));
    agl::record::BindVertexStates(holder, vertices);
    agl::record::BindVertexBuffers(holder, vertices);
    agl::record::DrawIndices(holder, points, points.primitive, 1);
    agl::record::PopTarget(holder);

    agl::record::BarrierTarget always;
    always.pPool = &view.buffer;
    agl::record::Barrier(holder, always, {kTargetWrites});
    for (s32 i = 0; i < view.resultCount; ++i) {
        CopyTexture(holder, reinterpret_cast<const agl::DynamicTexture&>(view.pResults[i].drawn), *view.pResults[i].pShown);
    }
}

u32 LensFlare::GetVariationIndex(const Part& part, s32 kind, bool hasSecond) const {
    const bool isWhite = part.color[0] == 1.0f && part.color[1] == 1.0f && part.color[2] == 1.0f && part.color[3] == 1.0f;
    const bool isPlain = isWhite && part.unk98 == 1.0f;
    const u32 base = (pExtraBlock != nullptr ? 0x60u : 0u) + (static_cast<u32>(kind) << 5);
    const u32 index = base | static_cast<u32>(part.option4) << 4 | static_cast<u32>(part.option3) << 3 |
                      static_cast<u32>(part.option2) << 2 | (isPlain ? 0u : 2u);
    return index + (hasSecond ? 1u : 0u);
}

void LensFlare::DrawItem(agl::DrawHolder& holder, u32 viewIndex, const Parameters& parameters, const Item& item,
                         const LensFlareOcclusion& hidden, s32& blend) {
    const Part* pPart = static_cast<u32>(item.index) < parameters.partCount ? parameters.ppParts[item.index] : nullptr;
    if (pPart == nullptr || pPart->isOn == 0) return;
    const Part& part = *pPart;
    Texture* pOwn = GetTexture(part.texture);
    agl::TextureSamplerData* pTexture = item.pTexture;
    if (pTexture == nullptr && pOwn != nullptr && pOwn->isLoaded != 0) pTexture = &pOwn->sampler;
    if (pTexture == nullptr) return;
    agl::TextureSamplerData* pSecond = item.pSecondTexture;
    Texture* pOwnSecond = pSecond == nullptr ? GetTexture(part.secondTexture) : nullptr;
    if (pOwnSecond != nullptr && pOwnSecond->isLoaded != 0) pSecond = &pOwnSecond->sampler;

    if (blend != part.blend) {
        constexpr u8 kBlend_One = 2;
        constexpr u8 kBlend_SourceAlpha = 5;
        constexpr u8 kBlend_OneMinusSourceAlpha = 6;
        constexpr u8 kEquation_Add = 1;
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.flags |= 1u;
        state.blend[0].colorEquation = state.blend[0].alphaEquation = kEquation_Add;
        if (part.blend == Part::Blend_Add || part.blend == Part::Blend_Over) {
            state.blend[0].srcColor = state.blend[0].srcAlpha = kBlend_SourceAlpha;
            state.blend[0].dstColor = state.blend[0].dstAlpha = part.blend == Part::Blend_Add ? kBlend_One : kBlend_OneMinusSourceAlpha;
        }
        agl::record::Apply(holder, state);
        blend = part.blend;
    }

    const agl::ShaderProgram& program = *GetVariations(kProgram_Flare).GetVariation(GetVariationIndex(part, parameters.kind, pSecond != nullptr));
    agl::record::BindProgram(holder, program);
    const ViewBlocks& blocks = *ppViewBlocks[viewIndex];
    BindBlock(holder, program, blocks.pBlocks[static_cast<u32>(item.index) < blocks.count ? item.index : 0]);
    agl::record::BindTexture(holder, program, 0, AsSampler(hidden.GetView(viewIndex).pResults[0].sampler));
    agl::record::BindTexture(holder, program, 1, AsSampler(*pTexture));
    if (pSecond != nullptr) agl::record::BindTexture(holder, program, 2, AsSampler(*pSecond));
    if (pExtraBlock != nullptr) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(holder, *pExtraBlock, program.GetStorageBlockLocation(0), 0);
    }
    const u32 shape = (part.hasOtherShape == 1 ? 2u : 0u) + (pOwn != nullptr && (pOwn->flags & 1) != 0 ? 1u : 0u);
    agl::record::BindVertexStates(holder, vertices[shape]);
    agl::record::BindVertexBuffers(holder, vertices[shape]);
    const agl::IndexStream& indices = pSystem->shapes[shape].indices;
    agl::record::DrawIndices(holder, indices, indices.primitive, 1);
}

void LensFlare::Draw(agl::DrawHolder& holder, u32 viewIndex, agl::RenderBuffer& buffer, const agl::Viewport& viewport,
                     const LensFlareOcclusion& hidden) {
    agl::record::BeginTargets(holder, buffer, 0);
    agl::record::SetViewport(holder, viewport, buffer);
    s32 blend = 2;   // (none yet)
    if (itemCount > 0) {
        const auto& parameters = *reinterpret_cast<const Parameters*>(engine::GetCalls().lens_flare_parameters(this));
        for (s32 i = 0; i < itemCount; ++i) DrawItem(holder, viewIndex, parameters, *ppItems[i], hidden, blend);
    }
    EndBuffer(holder, buffer);
}

void DrawLensFlares(agl::DrawHolder& holder, const ViewItemRenderer& renderer, u32 view, agl::RenderBuffer& buffer,
                    const agl::Viewport& viewport) {
    const ViewItemSet* pItems = renderer.pItems;
    if (pItems == nullptr || renderer.pOptions->enable != 1 || pItems->enable == 0) return;
    if (pItems->mode != 2 && pItems->mode <= 3) return;
    for (s32 i = 0; i < pItems->itemCount; ++i) {
        auto& flare = *static_cast<LensFlare*>(pItems->ppItems[i]);
        if (flare.isOn != 1 || flare.GetView(view).isOn == 0) continue;
        flare.occlusion.Draw(holder, view, *buffer.GetRenderTargetDepth());
        constexpr u32 kVirtual_Draw = 0x138 / 8;
        void* pCode = engine::GetVirtual(&flare, kVirtual_Draw);
        engine::GetCalls().lens_flare_draw(pCode, &flare, &holder, view, &buffer, &viewport, &flare.GetView(view), &flare.occlusion);
    }
}

}  // namespace gsys
