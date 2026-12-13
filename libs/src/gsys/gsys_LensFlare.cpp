// The lens flares: how much of each light can be seen, and the shapes drawn over the picture.
#include "gsys/gsys_LensFlare.h"

#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneDispatch.h"

extern "C" const agl::RenderBufferClearValues hr_pDefaultClearValues;

namespace gsys {

namespace {

const agl::ShaderProgramVariations& GetVariations(agl::SystemShaderProgram index) {
    return *agl::record::GetSystemProgram(index).pVariations;
}

agl::TextureSampler& AsSampler(agl::TextureSamplerData& sampler) { return sampler; }

/// Rows of four words into a member's array: whole when its elements are vec4s, else one by one at its stride
void WriteMemberRows(const agl::UniformBlock& block, s32 member, const nn::util::Float4* pRows, s32 rowCount) {
    constexpr u32 kRowWords = 4;
    const u32 stride = block.GetMemberStride(member);
    u8* pData = block.GetMemberData(member);
    if (stride == kRowWords) {
        nn::util::CopyMemory(pData, pRows, static_cast<usize>(rowCount) * sizeof(nn::util::Float4));
        return;
    }
    for (s32 row = 0; row < rowCount; ++row) {
        nn::util::CopyMemory(pData + static_cast<usize>(row) * stride * sizeof(u32), &pRows[row], sizeof(nn::util::Float4));
    }
}

template <typename T>
void WriteMemberValue(const agl::UniformBlock& block, s32 member, const T& value) {
    nn::util::CopyMemory(block.GetMemberData(member), &value, sizeof(T));
}

void BindBlock(agl::DrawHolder& holder, const agl::ShaderProgram& program, const agl::UniformBlock& block) {
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetUniformBlockLocation(0), 0);
}

}  // namespace

void LensFlareOcclusion::WriteBlock(u32 viewIndex) {
    if ((flags & Flag_On) == 0) return;
    const View& view = GetView(viewIndex);
    const agl::UniformBlock& block = view.block;
    WriteMemberRows(block, View::Member_Rows0, view.rows0, 3);
    WriteMemberRows(block, View::Member_Rows1, view.rows1, 3);
    WriteMemberRows(block, View::Member_Rows2, view.rows2, 4);
    nn::util::CopyMemory(block.GetMemberData(View::Member_Unk128), view.unk128, sizeof(view.unk128));
    WriteMemberValue(block, View::Member_Unk338, view.unk338);
    WriteMemberValue(block, View::Member_Range, view.unk33c - view.unk338);
    WriteMemberValue(block, View::Member_Unk344, view.unk344);
    WriteMemberValue(block, View::Member_Unka4, unka4);
    WriteMemberValue(block, View::Member_Unkac, (view.flags & View::Flag_DepthIsReversed) != 0 ? unkac : -unkac);
    WriteMemberValue(block, View::Member_Unk138, view.unk138);
    WriteMemberValue(block, View::Member_Unk13c, view.unk13c);
    WriteMemberValue(block, View::Member_Unk140, view.unk140);
    WriteMemberValue(block, View::Member_Unk144, view.unk144);
    WriteMemberValue(block, View::Member_Unk148, view.unk148);
    WriteMemberValue(block, View::Member_Unk14c, view.unk14c);
    WriteMemberValue(block, View::Member_Unk150, view.unk150);
    block.FlushCurrentCopy();
}

void LensFlareOcclusion::Draw(agl::DrawHolder& holder, u32 viewIndex, agl::RenderTarget& depthTarget) {
    if ((flags & Flag_On) == 0) return;
    constexpr u32 kTargetWrites = agl::record::BarrierStages::Primitives;
    View& view = GetView(viewIndex);
    const agl::TextureData& depth = agl::record::GetShown(depthTarget);
    agl::record::Barrier(depth.memory, holder, {kTargetWrites});

    const u32 targets = (flags & Flag_TwoTargets) != 0 ? 3u : 1u;
    agl::record::SetUpTargets(view.buffer, holder, view.viewport, targets, targets,
                              hr_pDefaultClearValues);
    agl::record::Apply(state, holder);

    // outside of the picture nothing is hidden: the border is the far end of the depth
    view.depth.Show(depth);
    f32 border = (view.flags & View::Flag_DepthIsReversed) != 0 ? 0.0f : 1.0f;
    if ((flags & Flag_OtherBorder) != 0) border = 1.0f - border;
    constexpr u32 kDirty_Border = 1u << 5;
    view.depth.dirty |= kDirty_Border;
    for (f32& value : view.depth.desc.borderColor) value = border;

    agl::record::SetViewport(view.viewport, holder, view.buffer);
    const agl::ShaderProgram& program = *GetVariations(agl::SystemShaderProgram::OcclusionRenderer).GetVariation(flags >> 2 & 3u);
    agl::record::BindProgram(program, holder);
    BindBlock(holder, program, view.block);
    agl::record::BindTexture(program, holder, 0, AsSampler(view.depth));
    agl::record::BindVertexStates(vertices, holder);
    agl::record::BindVertexBuffers(vertices, holder);
    agl::record::DrawIndices(points, holder, points.primitive, 1);
    agl::record::PopTarget(holder);

    agl::record::Barrier(holder, kTargetWrites);
    for (s32 i = 0; i < view.resultCount; ++i) {
        CopyTexture(reinterpret_cast<const agl::DynamicTexture&>(view.pResults[i].drawn), holder, *view.pResults[i].pShown);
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
        agl::record::Apply(state, holder);
        blend = part.blend;
    }

    const agl::ShaderProgram& program =
        *GetVariations(agl::SystemShaderProgram::OccludedEffectLensflare).GetVariation(GetVariationIndex(part, parameters.kind, pSecond != nullptr));
    agl::record::BindProgram(program, holder);
    const ViewBlocks& blocks = *ppViewBlocks[viewIndex];
    BindBlock(holder, program, blocks.pBlocks[static_cast<u32>(item.index) < blocks.count ? item.index : 0]);
    agl::record::BindTexture(program, holder, 0, AsSampler(hidden.GetView(viewIndex).pResults[0].sampler));
    agl::record::BindTexture(program, holder, 1, AsSampler(*pTexture));
    if (pSecond != nullptr) agl::record::BindTexture(program, holder, 2, AsSampler(*pSecond));
    if (pExtraBlock != nullptr) {
        agl::record::ResolveProgram(program.state.lock, program);
        agl::record::BindBlock(*pExtraBlock, holder, program.GetStorageBlockLocation(0), 0);
    }
    const u32 shape = (part.hasOtherShape == 1 ? 2u : 0u) + (pOwn != nullptr && (pOwn->flags & 1) != 0 ? 1u : 0u);
    agl::record::BindVertexStates(vertices[shape], holder);
    agl::record::BindVertexBuffers(vertices[shape], holder);
    const agl::IndexStream& indices = pSystem->shapes[shape].indices;
    agl::record::DrawIndices(indices, holder, indices.primitive, 1);
}

void LensFlare::Draw(agl::DrawHolder& holder, u32 viewIndex, agl::RenderBuffer& buffer, const agl::Viewport& viewport,
                     const LensFlareOcclusion& hidden) {
    agl::record::BeginTargets(buffer, holder, 0);
    agl::record::SetViewport(viewport, holder, buffer);
    s32 blend = 2;   // (none yet)
    if (itemCount > 0) {
        const Parameters& parameters = GetParameters();
        for (s32 i = 0; i < itemCount; ++i) DrawItem(holder, viewIndex, parameters, *ppItems[i], hidden, blend);
    }
    agl::record::PopTarget(holder);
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
        flare.Draw(holder, view, buffer, viewport, flare.occlusion);
    }
}

}  // namespace gsys
