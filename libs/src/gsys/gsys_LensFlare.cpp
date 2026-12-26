// The lens flares: how much of each light can be seen, and the shapes drawn over the picture.
#include "gsys/gsys_LensFlare.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <new>

#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureRegistry.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ViewBlockShapeItem.h"
#include "nn/util/util_Math.h"
#include "ounce/ounce_Texels.h"

namespace gsys {

namespace {

constexpr s32 kObjectAlignment = 8;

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

/// (the projection's depth grows towards the eye)
bool IsDepthReversed(const LensFlareOcclusion::View& view) {
    return NN_UTIL_HAS_ANY(view.frustum.flags, sead::FrustumFlag::ProjectionSign);
}

/// A texel of four floats, linear or not, in memory of its own of the heap
agl::TextureData* NewTexel(agl::GPUMemAddress& memory, agl::DynamicTextureShapeFlag flags, agl::detail::MemoryAttribute attribute, sead::Heap* pHeap) {
    auto* pTexture = new (agl::detail::AllocHeapMemory(pHeap, sizeof(agl::TextureData), kObjectAlignment)) agl::TextureData;
    pTexture->format = agl::TextureFormat::R32_G32_B32_A32_Float;
    pTexture->SetUpShape(agl::DynamicTextureShape::Type_2d, 1, 1, 1, 1, flags, 0);
    memory = agl::NewGPUMemBlock(agl::MakeBlockDesc(pTexture->shape, attribute, pHeap));
    pTexture->Place(memory, 0);
    return pTexture;
}

}  // namespace

void LensFlareOcclusion::Result::Construct() {
    pShown = nullptr;
    pDrawn = nullptr;
    for (agl::GPUMemAddress* pMemory : {&shownMemory, &drawnMemory}) *pMemory = agl::GPUMemAddress();
    sampler.InitializeState();
    sampler.ShowDefault();
    target.Initialize(engine::pColorTargetVirtuals + agl::kVirtualTableHeader, 0, 0);
}

void LensFlareOcclusion::View::ClearTargets() {
    for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) buffer.SetRenderTargetColor(i, nullptr);
    buffer.SetRenderTargetDepth(nullptr);
}

void LensFlareOcclusion::View::Construct() {
    constexpr f32 kLargest = std::numeric_limits<f32>::max();
    block.ConstructOfGame();
    std::memset(unk128, 0, sizeof(unk128));
    unk138 = unk13c = unk140 = unk144 = unk148 = unk14c = unk150 = 0.0f;
    frustum.ConstructOfGame(static_cast<u8>(agl::s_GraphicsDepthMode));
    depth.InitializeState();
    depth.ShowDefault();
    viewport.vtable = agl::record::GetViewportVirtuals();
    viewport.bounds = {kLargest, kLargest, -kLargest, -kLargest, agl::s_ViewportMode, 0.0f, 1.0f};
    buffer.SetVtable(engine::pRenderBufferVtable + 2);
    buffer.SetVirtualSize(1.0f, 1.0f);
    buffer.SetPhysicalArea(0.0f, 0.0f, 1.0f, 1.0f);
    ClearTargets();
    resultCount = 0;
    pResults = nullptr;
}

void LensFlareOcclusion::View::AllocateResults(sead::Heap* pHeap) {
    constexpr s32 kResultCount = 2;
    auto* pNewResults = static_cast<Result*>(agl::detail::AllocHeapMemory(pHeap, kResultCount * sizeof(Result), kObjectAlignment));
    if (pNewResults == nullptr) return;
    for (s32 i = 0; i < kResultCount; ++i) pNewResults[i].Construct();
    pResults = pNewResults;
    resultCount = kResultCount;
}

void LensFlareOcclusion::AllocateViews(s32 count, sead::Heap* pHeap) {
    if (count < 1) return;
    auto* pNewViews = static_cast<View*>(agl::detail::AllocHeapMemory(pHeap, static_cast<u64>(count) * sizeof(View), kObjectAlignment));
    if (pNewViews == nullptr) return;
    for (s32 i = 0; i < count; ++i) pNewViews[i].Construct();
    viewCount = static_cast<u32>(count);
    pViews = pNewViews;
}

void LensFlareOcclusion::View::MakeDrawnTexture(Result& result, sead::Heap* pHeap) {
    result.pDrawn = NewTexel(result.drawnMemory, agl::DynamicTextureShapeFlag::None, agl::detail::MemoryAttribute::Compressible, pHeap);
}

void LensFlareOcclusion::View::MakeShownTexture(Result& result, sead::Heap* pHeap) {
    result.pShown = NewTexel(result.shownMemory, agl::DynamicTextureShapeFlag::Linear, agl::detail::MemoryAttribute::CpuCached, pHeap);
    std::memset(result.pShown->GetCpuAddress(), 0, result.pShown->shape.size);
    ounce::HandOverWrittenStorage(*result.pShown);   // DEVIATION(texture-storage-handed-over)
    OUNCE_DEVIATION(texture-storage-handed-over);
}

void LensFlareOcclusion::View::Initialize(const agl::UniformBlock* pFirstBlock, sead::Heap* pHeap) {
    using MemberType = agl::UniformBlockMemberType;
    constexpr u32 kFloatMemberCount = 12;
    constexpr u32 kMemberCount = 4 + kFloatMemberCount;
    constexpr s32 kCopies = 2;
    std::memset(cleared154, 0, sizeof(cleared154));
    if (pFirstBlock == nullptr) {
        block.Declare(kMemberCount, pHeap);
        block.AddMember(MemberType::Vec4, 3);
        block.AddMember(MemberType::Vec4, 3);
        block.AddMember(MemberType::Vec4, 4);
        block.AddMember(MemberType::Vec4, 1);
        for (u32 i = 0; i < kFloatMemberCount; ++i) block.AddMember(MemberType::Float, 1);
    } else {
        block.ShareLayout(*pFirstBlock);
    }
    block.AllocateMemory(pHeap, kCopies, 1);

    depth.SetBorderColor(1.0f);
    depth.SetWrap(agl::SamplerWrap::ClampToBorder);
    depth.SetFilter(agl::SamplerFilter::Nearest, agl::SamplerFilter::Nearest, agl::SamplerMipFilter::None);

    ClearTargets();
    AllocateResults(pHeap);
    for (s32 i = 0; i < resultCount; ++i) MakeDrawnTexture(pResults[i], pHeap);
    for (s32 i = 0; i < resultCount; ++i) {
        Result& result = pResults[i];
        MakeShownTexture(result, pHeap);
        result.sampler.Show(*result.pShown);
        result.sampler.SetFilter(agl::SamplerFilter::Nearest, agl::SamplerFilter::Nearest, agl::SamplerMipFilter::Nearest);
        result.sampler.SetWrap(agl::SamplerWrap::Repeat);
        const agl::TextureData& drawn = result.drawnMemory.pPool != nullptr ? *result.pDrawn : *result.pShown;
        result.target.Show(drawn, result.target.level, result.target.layer);
        buffer.SetRenderTargetColor(i, &result.target);
    }

    // the buffer as large as its first target, the viewport as large as the buffer
    const agl::RenderTarget& target = *buffer.GetRenderTargetColor(0);
    const f32 width = static_cast<f32>(target.texture.shape.GetLevelWidth(target.level));
    const f32 height = static_cast<f32>(target.texture.shape.GetLevelHeight(target.level));
    buffer.SetVirtualSize(width, height);
    buffer.SetPhysicalArea(0.0f, 0.0f, width, height);
    const agl::ViewportBounds bounds = agl::CalcViewportBounds(width, height, viewport.bounds.mode);
    viewport.bounds.x0 = bounds.x0;
    viewport.bounds.y0 = bounds.y0;
    viewport.bounds.x1 = bounds.x1;
    viewport.bounds.y1 = bounds.y1;
}

void LensFlareOcclusion::Initialize(u32 newViewCount, sead::Heap* pHeap) {
    constexpr f32 kPi = 3.14159274f;
    AllocateViews(static_cast<s32>(newViewCount), pHeap);
    for (u32 i = 0; i < viewCount; ++i) pViews[i].Initialize(i == 0 ? nullptr : &pViews[0].block, pHeap);
    points.Initialize(pointAngle * kPi, pHeap);
    points.Write(pointAngle * kPi, pointCount, pointTurns);
}

void LensFlareOcclusion::Points::Initialize(f32 angle, sead::Heap* pHeap) {
    constexpr s32 kBufferCount = 3;
    constexpr s32 kTurns = 8;
    agl::GPUMemBlockDesc desc;
    desc.size = Capacity;
    desc.pHeap = pHeap;
    desc.alignment = alignof(Vertex);
    desc.pName = engine::pUnknownName;
    capacity = Capacity;
    agl::AllocGPUMemBlockOfKind(vertexMemory, desc, sizeof(Vertex));
    agl::AllocGPUMemBlockOfKind(indexMemory, desc, sizeof(u16));
    vertices.Initialize(kBufferCount, pHeap);
    Write(angle, Capacity, kTurns);
}

LensFlareOcclusion::Points::Vertex LensFlareOcclusion::Points::MakePoint(f32 angle, s32 index, s32 count, s32 turns) {
    const f32 radiusStep = 1.0f / static_cast<f32>(turns * count) * static_cast<f32>(turns);
    const f32 pointAngle = angle * static_cast<f32>(turns) * static_cast<f32>(index);
    return {radiusStep * static_cast<f32>(index), std::sin(pointAngle), std::cos(pointAngle)};
}

f32 LensFlareOcclusion::Points::SumWeights(f32 angle, s32 weightCount) {
    const f32 step = 1.0f / static_cast<f32>(weightCount);
    const f32 angleSine = std::sin(angle);
    const f32 angleCosine = std::cos(angle);
    f32 sine = 0.0f;
    f32 cosine = 1.0f;
    f32 sum = 0.0f;
    for (s32 i = 0; i < weightCount; ++i) {
        const f32 oldSine = sine;
        sine = nn::util::math::fma(angleSine, cosine, angleCosine * oldSine);
        cosine = nn::util::math::fma(angleCosine, cosine, oldSine * -angleSine);
        if (cosine > 0.0f) sum = nn::util::math::fma(step * cosine, static_cast<f32>(i), sum);
    }
    return sum;
}

void LensFlareOcclusion::Points::Write(f32 angle, s32 count, s32 turns) {
    constexpr u32 kFormat_Float = 10;
    if (count > 0) {
        auto* pVertices = reinterpret_cast<Vertex*>(static_cast<u8*>(vertexMemory.GetMemoryPool()->GetCpuAddress()) + vertexMemory.GetMemoryPoolOffset());
        auto* pIndices = reinterpret_cast<u16*>(static_cast<u8*>(indexMemory.GetMemoryPool()->GetCpuAddress()) + indexMemory.GetMemoryPoolOffset());
        for (s32 i = 0; i < count; ++i) {
            pVertices[i] = MakePoint(angle, i, count, turns);
            pIndices[i] = static_cast<u16>(i);
        }
    }
    weightScale = 1.0f / SumWeights(angle, turns * count);

    vertexBuffer.SetUp(agl::GPUMemAddress(vertexMemory), sizeof(Vertex), static_cast<u64>(static_cast<s64>(count)) * sizeof(Vertex));
    vertexBuffer.SetElement(0, kFormat_Float, NN_OFFSETOF(Vertex, radius), false);
    vertexBuffer.SetElement(1, kFormat_Float, NN_OFFSETOF(Vertex, sine), false);
    vertexBuffer.SetElement(2, kFormat_Float, NN_OFFSETOF(Vertex, cosine), false);
    for (s8 i = 0; i < 3; ++i) vertices.SetAttribute(i, &vertexBuffer, i);
    vertices.SetUpStates();
    indices.SetUp(agl::GPUMemAddress(indexMemory), nn::gfx::IndexType::UnsignedShort, static_cast<u32>(count));
    indices.primitive = nn::gfx::DrawPrimitive::Points;
}

void LensFlareOcclusion::WriteBlock(u32 viewIndex) {
    if ((flags & Flag_On) == 0) return;
    const View& view = GetView(viewIndex);
    const agl::UniformBlock& block = view.block;
    WriteMemberRows(block, View::Member_Rows0, view.rows0, 3);
    WriteMemberRows(block, View::Member_Rows1, view.rows1, 3);
    WriteMemberRows(block, View::Member_Rows2, view.rows2, 4);
    nn::util::CopyMemory(block.GetMemberData(View::Member_Unk128), view.unk128, sizeof(view.unk128));
    WriteMemberValue(block, View::Member_Near, view.frustum.nearZ);
    WriteMemberValue(block, View::Member_Range, view.frustum.farZ - view.frustum.nearZ);
    WriteMemberValue(block, View::Member_Aspect, view.frustum.aspect);
    WriteMemberValue(block, View::Member_Unka4, unka4);
    WriteMemberValue(block, View::Member_Unkac, IsDepthReversed(view) ? unkac : -unkac);
    WriteMemberValue(block, View::Member_Unk138, view.unk138);
    WriteMemberValue(block, View::Member_Unk13c, view.unk13c);
    WriteMemberValue(block, View::Member_Unk140, view.unk140);
    WriteMemberValue(block, View::Member_Unk144, view.unk144);
    WriteMemberValue(block, View::Member_Unk148, view.unk148);
    WriteMemberValue(block, View::Member_Unk14c, view.unk14c);
    WriteMemberValue(block, View::Member_Unk150, view.unk150);
}

void LensFlareOcclusion::Draw(agl::DrawHolder& holder, u32 viewIndex, agl::RenderTarget& depthTarget) {
    if ((flags & Flag_On) == 0) return;
    constexpr u32 kTargetWrites = agl::record::BarrierStages::Primitives;
    View& view = GetView(viewIndex);
    const agl::TextureData& depth = agl::record::GetShown(depthTarget);
    agl::record::Barrier(depth.memory, holder, {kTargetWrites});

    const u32 targets = (flags & Flag_TwoTargets) != 0 ? 3u : 1u;
    agl::record::SetUpTargets(view.buffer, holder, view.viewport, targets, targets,
                              agl::s_DefaultClearValues);
    agl::record::Apply(state, holder);

    // outside of the picture nothing is hidden: the border is the far end of the depth
    view.depth.Show(depth);
    f32 border = IsDepthReversed(view) ? 0.0f : 1.0f;
    if ((flags & Flag_OtherBorder) != 0) border = 1.0f - border;
    view.depth.SetBorderColor(border);

    agl::record::SetViewport(view.viewport, holder, view.buffer);
    const agl::ShaderProgram& program = *agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::OcclusionRenderer).GetVariation(flags >> 2 & 3u);
    agl::record::BindProgram(program, holder);
    BindBlock(holder, program, view.block);
    agl::record::BindTexture(program, holder, 0, AsSampler(view.depth));
    agl::record::BindVertexStates(points.vertices, holder);
    agl::record::BindVertexBuffers(points.vertices, holder);
    agl::record::DrawIndices(points.indices, holder, points.indices.primitive, 1);
    agl::record::PopTarget(holder);

    agl::record::Barrier(holder, kTargetWrites);
    for (s32 i = 0; i < view.resultCount; ++i) {
        CopyTexture(view.pResults[i].target.texture, holder, *view.pResults[i].pShown);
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
        *agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::OccludedEffectLensflare).GetVariation(GetVariationIndex(part, parameters.kind, pSecond != nullptr));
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

const LensFlare::Parameters* LensFlare::GetParameters() const {
    if (pParameterObject == nullptr) return nullptr;
    return reinterpret_cast<const Parameters*>(
        pParameterObject->Cast(engine::MakeTypeObject(engine::pViewBlockOwnerType, engine::pViewBlockOwnerTypeVtable)));
}

void LensFlare::Draw(agl::DrawHolder& holder, u32 viewIndex, agl::RenderBuffer& buffer, const agl::Viewport& viewport,
                     const LensFlareOcclusion& hidden) {
    agl::record::BeginTargets(buffer, holder, 0);
    agl::record::SetViewport(viewport, holder, buffer);
    s32 blend = 2;   // (none yet)
    if (itemCount > 0) {
        const Parameters& parameters = *GetParameters();
        for (s32 i = 0; i < itemCount; ++i) DrawItem(holder, viewIndex, parameters, *ppItems[i], hidden, blend);
    }
    agl::record::PopTarget(holder);
}

void DrawLensFlares(agl::DrawHolder& holder, const ViewItemRenderer& renderer, u32 view, agl::RenderBuffer& buffer,
                    const agl::Viewport& viewport) {
    const ViewItemSet* pItems = renderer.pItems;
    if (pItems == nullptr || renderer.pOptions->occludedEffect != 1 || pItems->enable == 0) return;
    if (pItems->mode != 2 && pItems->mode <= 3) return;
    for (s32 i = 0; i < pItems->itemCount; ++i) {
        auto& flare = *static_cast<LensFlare*>(pItems->ppItems[i]);
        if (flare.isOn != 1 || flare.GetView(view).isOn == 0) continue;
        flare.occlusion.Draw(holder, view, *buffer.GetRenderTargetDepth());
        flare.Draw(holder, view, buffer, viewport, flare.occlusion);
    }
}

}  // namespace gsys
