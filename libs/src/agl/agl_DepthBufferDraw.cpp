#include "agl/agl_DepthBufferDraw.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_GameLayer.h"
#include <algorithm>

#include "agl/agl_ComputeList.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_JobWork.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_StageSlots.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "ounce/ounce_RenderLists.h"

namespace agl {

namespace {

constexpr u32 kTextureOption = 4;     // of the depth's textures (DynamicTextureDesc::unk30, meaning U)
constexpr u32 kColor0 = nn::gfx::ChannelMask_Rgba;
constexpr u32 kColor0And1 = nn::gfx::ChannelMask_Rgba | (nn::gfx::ChannelMask_Rgba << 4);
constexpr u32 kColor2 = nn::gfx::ChannelMask_Rgba << 8;
constexpr u32 kFragmentsBefore = nn::gfx::BarrierBit_InvalidateTexture;
constexpr u32 kTexturesAfter = nn::gfx::BarrierBit_OrderFragments;
constexpr u32 kTexturesAndLaterAfter = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_OrderFragments;
constexpr u32 kFragmentsBeforeAllAfter = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_InvalidateTexture;
constexpr u32 kL2Cache = nn::gfx::BarrierBit_InvalidateL2Cache;
constexpr u32 kStorageBarrier = nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_InvalidateShader;
constexpr s32 kCellsPerGroup = 32;

// What the passes' programs are told, as the options of their variations
constexpr u32 kLinearOption_Base = 0;
constexpr u32 kLinearOption_Raw = 1;   // the raw depth is written too (DrawFullFromHalf)
constexpr u32 kLinearOption_Orthographic = 2;
constexpr u32 kLinearOption_Adjust = 3;
constexpr u32 kLinearOption_Pyramid = 4;
constexpr u32 kReducedOption_Linear = 0;
constexpr u32 kReducedOption_Raw = 1;
constexpr u32 kReducedOption_Orthographic = 2;
constexpr u32 kReducedOption_FromRaw = 3;
constexpr u32 kReducedOption_Grid = 4;
constexpr u32 kReducedOption_Range = 5;
constexpr u32 kReducedOption_Pyramid = 6;
constexpr u32 kReducedOption_MakesRange = 7;
constexpr u32 kGridOption_Step = 0;
constexpr u32 kGridOption_Kind = 1;
constexpr u32 kGridOption_Level = 2;
constexpr u32 kGridOption_Raw = 3;
constexpr u32 kGridStep_NearestZ = 2;
constexpr u32 kGridStep_Nearest = 3;
constexpr u32 kGridStep_FromFull = 4;
constexpr u32 kGridStep_FromReduced = 5;
constexpr u32 kGridStep_FromRange = 6;
constexpr u32 kGridStep_End = 7;
constexpr u32 kEndOption_Second = 0;
constexpr u32 kEndOption_FromRaw = 1;

using engine::TexturePlace;
constexpr TexturePlace kRawPlaces[DepthLevel::Count] = {TexturePlace::RawDepthFull, TexturePlace::RawDepthHalf, TexturePlace::RawDepthQuarter};
constexpr TexturePlace kLinearPlaces[DepthLevel::Count] = {TexturePlace::LinearDepthFull, TexturePlace::LinearDepthHalf, TexturePlace::LinearDepthQuarter};
const char* const kRawNames[DepthLevel::Count] = {"RawDepth(Full)", "RawDepth(Half)", "RawDepth(Quat)"};
const char* const kLinearNames[DepthLevel::Count] = {"Nld(Full)", "Nld(Half)", "Nld(Quat)"};

void Barrier(DrawHolder& holder, u32 bits) {
    const bool takesL2 = (GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? bits | kL2Cache : bits);
}

void DispatchCells(DrawHolder& holder, s32 cells) {
    nn::gfx::CommandBuffer(holder.pCommands).Dispatch((cells - 1) / kCellsPerGroup + 1, 1, 1);
}

void DrawQuad(DrawHolder& holder, bool isDrawn) {
    if (!isDrawn) return;
    const auto& meshes = *agl::s_pPrimitiveMeshes;
    const auto& quad = meshes.screenQuad.triangles;
    record::DrawIndices(quad, holder, quad.primitive, 1);
}

void BindQuad(DrawHolder& holder) {
    const auto& quad = agl::s_pPrimitiveVertexArrays->screenQuad;
    record::BindVertexStates(quad, holder);
    record::BindVertexBuffers(quad, holder);
}

/// The images from a slot of the program on
void BindImages(DrawHolder& holder, const ShaderProgram& program, TextureImage* pImages, s32 count) {
    record::ResolveProgram(program.state.lock, program);
    const u32 location = program.pImageLocations[0].location;
    for (s32 i = 0; i < count; ++i) {
        if (!BindImage(pImages[i], holder, location, i)) return;
    }
}

void BindTexture(DrawHolder& holder, const ShaderProgram& program, u32 slot, TextureSamplerData& sampler) {
    record::BindTexture(program, holder, slot, sampler);
}

const record::ShownTexture& GetShown(const void* pTexture) { return record::GetShown(*static_cast<const DynamicTexture*>(pTexture)); }

DynamicTextureDesc MakeDesc(const char* pName, TextureFormat format, u32 width, u32 height) {
    DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = width;
    desc.height = height;
    desc.unk30 = kTextureOption;
    return desc;
}

RenderBufferClearValues MakeClearValues(f32 color, f32 depth) {
    RenderBufferClearValues values;
    for (auto& target : values.colors) {
        for (f32& channel : target) channel = color;
    }
    values.depth = depth;
    return values;
}

}  // namespace

void DepthPyramid::Release() {
    record::FreeTexture(pTexture);
    width = 0;
    height = 0;
    record::SetSamplerTexture(&sampler, *s_pPrimitiveTextures->Get(PrimitiveTexture::White2D));
}

void DepthBufferDraw::SetTexture(u32 level, u32 kind, const DynamicTexture& texture) {
    DepthLevel& size = levels[level];
    DepthLevel::Kind& target = size.kinds[kind];
    target.pTexture = const_cast<DynamicTexture*>(&texture);
    const record::ShownTexture& shown = record::GetShown(texture);
    for (TextureSamplerData& sampler : target.samplers) record::SetSamplerTexture(&sampler, shown);
    if (kind == DepthLevel::Raw) {
        record::SetTargetTexture(size.GetDepthTarget(), shown);
    } else {
        record::SetTargetTexture(size.GetColorTarget(), shown);
    }
}

void DepthBufferDraw::AllocateRaw(DrawHolder& holder, u32 level, bool gridOption) {
    DepthLevel& size = levels[level];
    size.flags = gridOption ? size.flags | DepthLevel::Flag_GridOption : size.flags & static_cast<u8>(~DepthLevel::Flag_GridOption);
    const DynamicTexture& texture =
        record::AllocateTexture(holder, MakeDesc(kRawNames[level], size.kinds[DepthLevel::Raw].format, size.width, size.height), kRawPlaces[level]);
    SetTexture(level, DepthLevel::Raw, texture);
    if (level == 0) WriteTextureHandle(holder, gridOption);
    const u32 pyramidLevel = (flags & Flag_Half) != 0 ? (flags & Flag_PyramidHalf) / Flag_PyramidHalf : 0u;
    if ((flags & Flag_Pyramid) == 0 || pyramidLevel != level) return;
    pyramid.Release();
    AllocateReducedShadow(&pyramid, holder, const_cast<DynamicTexture*>(&texture), level == 0 ? 1u : 0u);
}

/// The whole depth's texture for the grid's first step, which takes it from a table
void DepthBufferDraw::WriteTextureHandle(DrawHolder& holder, bool gridOption) {
    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExComputeOcclusion);
    const u32 variation = variations.GetOptionStride(kGridOption_Step) + variations.GetOptionStride(kGridOption_Kind) * 2 +
                          (gridOption ? variations.GetOptionStride(kGridOption_Raw) : 0u);
    const ShaderProgram& program = *variations.GetVariation(variation);
    u64* pTable = pHandleTables[GetBuffer().viewBlock.GetCurrentCopy()];
    record::ResolveProgram(program.state.lock, program);
    for (u32 i = 0; i < handleCount; ++i) {
        if (pHandleLocations[i] != program.pTextureLocations[0].location) continue;
        TextureSamplerData& sampler = levels[0].kinds[DepthLevel::Raw].samplers[DepthLevel::Sampler_A];
        sampler.Refresh();
        if (sampler.HasIds()) pTable[i] = sampler.GetHandle();
        return;
    }
}

void DepthBufferDraw::AllocateLinear(DrawHolder& holder, u32 level) {
    DepthLevel& size = levels[level];
    SetTexture(level, DepthLevel::Linear,
               record::AllocateTexture(holder, MakeDesc(kLinearNames[level], size.kinds[DepthLevel::Linear].format, size.width, size.height),
                                       kLinearPlaces[level]));
}

void DepthBufferDraw::AllocateAdjust(DrawHolder& holder) {
    pEdgeAdjust = &record::AllocateTexture(
        holder, MakeDesc("agl::DepthBufferEx::EdgeAdjust", TextureFormat::R8_G8_Unorm, levels[0].width, levels[0].height), TexturePlace::EdgeAdjust);
    pBlurAdjust = &record::AllocateTexture(
        holder, MakeDesc("agl::DepthBufferEx::BlurAdjust", TextureFormat::R8_G8_B8_A8_Unorm, levels[1].width, levels[1].height), TexturePlace::BlurAdjust);
    record::SetSamplerTexture(&edgeAdjust, GetShown(pEdgeAdjust));
    record::SetSamplerTexture(&blurAdjust, GetShown(pBlurAdjust));
}

void DepthBufferDraw::ReleaseRaw(u32 level) {
    record::FreeTexture(levels[level].kinds[DepthLevel::Raw].pTexture);
    u32 pyramidLevel = 0;
    if ((flags & Flag_Half) != 0) {
        const bool hasReduced = levels[1].kinds[DepthLevel::Raw].pTexture != nullptr || levels[2].kinds[DepthLevel::Raw].pTexture != nullptr;
        pyramidLevel = hasReduced ? 1u : 0u;
    }
    if ((flags & Flag_Pyramid) != 0 && pyramidLevel == level) pyramid.Release();
}

void DepthBufferDraw::BindGrid(DrawHolder& holder, const ShaderProgram& program, u32 slot) const {
    reinterpret_cast<const record::DepthGridBlocks*>(this)->Bind(holder, program, static_cast<s32>(slot));
}

void DepthBufferDraw::DrawByCells(DrawHolder& holder, TextureSampler& texture) {
    constexpr u32 kSlot_Texture = 1;
    DrawState state;
    record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 1;
    state.flags = 0;
    state.colorMask = kColor0;
    record::Apply(state, holder);
    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExDrawOcclusion);
    const u32 option = (options & Options_MovesCells) != 0 ? 1u : 2u;
    const ShaderProgram& program = *variations.GetVariation(variations.GetOptionStride(0) * option);
    record::BindProgram(program, holder);
    BindGrid(holder, program, previousSlot);
    record::BindTexture(program, holder, kSlot_Texture, texture);
    const auto& box = agl::s_pPrimitiveVertexArrays->box;
    record::BindVertexStates(box, holder);
    record::BindVertexBuffers(box, holder);
    const IndexStream& triangles = agl::s_pPrimitiveMeshes->box.triangles;
    record::DrawIndices(triangles, holder, triangles.primitive, gridX * gridY);
}

void DepthBufferDraw::DrawLinear(DrawHolder& holder, u32 drawFlags) {
    const bool makesPyramid = (flags & (Flag_Pyramid | Flag_PyramidAtDraw | Flag_PyramidAtHalf)) == (Flag_Pyramid | Flag_PyramidAtDraw);
    const bool adjusts = pEdgeAdjust != nullptr && (flags & Flag_EdgeAdjust) != 0;
    const bool clearsBlurAdjust = pBlurAdjust != nullptr && (flags & Flag_BlurAdjust) != 0;
    DepthLevel& size = levels[0];

    DrawState state;
    record::Initialize(state);
    state.depthTest = drawFlags & Draw_Clear;
    state.depthWrite = 0;
    state.flags = 0;
    state.depthFunc = static_cast<u8>(nn::gfx::DepthFunc::Greater);
    state.colorMask = (state.colorMask & ~0xffu) | (adjusts ? kColor0And1 : kColor0);
    record::Apply(state, holder);

    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExToLinearFull);
    u32 variation = variations.GetOptionStride(kLinearOption_Base);
    if ((flags & Flag_Orthographic) != 0) variation += variations.GetOptionStride(kLinearOption_Orthographic);
    if (makesPyramid) variation += variations.GetOptionStride(kLinearOption_Pyramid);

    record::LocalColorTarget edgeTarget;
    record::LocalColorTarget blurTarget;
    record::LocalBuffer targets;
    targets.buffer.SetRenderTargetColor(0, &size.GetColorTarget());
    if (adjusts) {
        variation += variations.GetOptionStride(kLinearOption_Adjust);
        edgeTarget.SetTexture(pEdgeAdjust);
        blurTarget.SetTexture(pBlurAdjust);
        targets.buffer.SetRenderTargetColor(1, &edgeTarget.Get());
    }
    targets.SetSize(record::GetSize(size.GetColorTarget()));
    RenderBufferClearValues values = MakeClearValues(1.0f, 0.0f);
    targets.Begin(holder, 1, drawFlags & Draw_Clear, values);

    const ShaderProgram& program = *variations.GetVariation(variation);
    record::BindProgram(program, holder);
    BindTexture(holder, program, 0, size.kinds[DepthLevel::Raw].samplers[DepthLevel::Sampler_A]);
    BindTexture(holder, program, 2, levels[1].kinds[DepthLevel::Linear].samplers[0]);
    BindTexture(holder, program, 1, size.kinds[DepthLevel::Linear].samplers[DepthLevel::Sampler_A]);
    BindGrid(holder, program, NoSlot);
    BindQuad(holder);
    if (makesPyramid) BindImages(holder, program, pyramid.images, 2);
    DrawQuad(holder, (size.flags & DepthLevel::Flag_Linear) != 0);
    record::PopTarget(holder);
    if (record::GetShown(size.GetColorTarget()).memory.pPool != nullptr) Barrier(holder, kFragmentsBefore | kTexturesAfter);

    if (clearsBlurAdjust) {
        targets.buffer.SetRenderTargetColor(0, &edgeTarget.Get());
        targets.buffer.SetRenderTargetColor(1, nullptr);
        targets.SetSize(record::GetSize(edgeTarget.Get()));
        RenderBufferClearValues blurValues = MakeClearValues(1.0f, 0.0f);
        targets.Begin(holder, 1, 0, blurValues);
        DrawState noDepth;
        record::Initialize(noDepth);
        noDepth.depthTest = 0;
        noDepth.depthWrite = 0;
        noDepth.flags = 0;
        record::Apply(noDepth, holder);
        record::PopTarget(holder);
    }
    const bool waitsForRaw = (flags & Flag_BarrierLate) != 0;
    if (waitsForRaw && record::GetShown(&size.kinds[DepthLevel::Raw].samplers[DepthLevel::Sampler_A]).memory.pPool != nullptr) {
        Barrier(holder, kFragmentsBeforeAllAfter);
    }
    if (makesPyramid) pyramid.state = DepthPyramid::State_AfterFull;
}

void DepthBufferDraw::DrawFullFromHalf(DrawHolder& holder, bool drawsLinear, bool drawsRaw) {
    if (!drawsLinear && !drawsRaw) return;
    DepthLevel& full = levels[0];
    DrawState state;
    record::Initialize(state);
    state.depthTest = drawsRaw;
    state.depthFunc = static_cast<u8>(nn::gfx::DepthFunc::Less);
    state.flags &= ~nn::util::ToUnderlying(DrawState::BlendTarget::Target0);
    state.depthWrite = state.depthTest;
    record::Apply(state, holder);

    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExToLinearFull);
    const u32 orthographic = (flags & Flag_Orthographic) != 0 ? variations.GetOptionStride(kLinearOption_Orthographic) : 0u;
    const u32 variation = (drawsLinear ? variations.GetOptionStride(kLinearOption_Base) : 0u) + orthographic +
                          (drawsRaw ? variations.GetOptionStride(kLinearOption_Raw) : 0u);

    record::LocalBuffer targets;
    if (drawsLinear) targets.buffer.SetRenderTargetColor(0, &full.GetColorTarget());
    if (drawsRaw) targets.buffer.SetRenderTargetDepth(&full.GetDepthTarget());
    targets.SetSize(drawsLinear ? record::GetSize(full.GetColorTarget()) : record::GetSize(full.GetDepthTarget()));
    record::SetViewport(targets.viewport, holder, targets.buffer);
    record::BeginTargets(targets.buffer, holder, &targets.viewport, 0);

    const ShaderProgram& program = *variations.GetVariation(variation);
    record::BindProgram(program, holder);
    BindTexture(holder, program, 0, levels[1].kinds[DepthLevel::Raw].samplers[DepthLevel::Sampler_A]);
    BindGrid(holder, program, NoSlot);
    BindQuad(holder);
    DrawQuad(holder, (full.flags & DepthLevel::Flag_Linear) != 0);
    record::PopTarget(targets.buffer, holder);
    if (drawsLinear) record::Barrier(full.GetColorTarget().texture.memory, holder, {record::BarrierStages::Fragments});
    if (drawsRaw && (flags & Flag_BarrierLate) != 0) {
        record::Barrier(full.GetDepthTarget().texture.memory, holder, {record::BarrierStages::Primitives});
    }
}

u32 DepthBufferDraw::GetReducedVariation(const ShaderProgramVariations& variations, bool isHalf, bool fromLinear, bool writesImages) const {
    const bool usesGrid = (flags & Flag_Grid) != 0 && (options & Options_NoGridAtHalf) == 0;
    u32 variation = 0;
    if ((flags & Flag_Orthographic) != 0) variation += variations.GetOptionStride(kReducedOption_Orthographic);
    if (usesGrid && gridLevel == (isHalf ? 1 : 2)) variation += variations.GetOptionStride(kReducedOption_Grid);
    if (usesGrid && rangeLevel == (isHalf ? 0 : 1)) variation += variations.GetOptionStride(kReducedOption_Range);
    if (!fromLinear) variation += variations.GetOptionStride(kReducedOption_FromRaw);
    if (writesImages) variation += variations.GetOptionStride(kReducedOption_Pyramid);
    return variation;
}

void DepthBufferDraw::DrawReduced(DrawHolder& holder, u32 drawFlags, bool isHalf) {
    DepthLevel& size = levels[isHalf ? 1 : 2];
    DepthLevel& above = levels[isHalf ? 0 : 1];
    const bool isOff = (options & Options_NoHalf) != 0;
    const bool drawsLinear = (drawFlags & Draw_Linear) != 0 && (size.flags & DepthLevel::Flag_Linear) != 0 && !isOff;
    const bool drawsRaw = (drawFlags & Draw_Raw) != 0 && (size.flags & DepthLevel::Flag_Raw) != 0 && !isOff;
    const bool fromLinear = (drawFlags & Draw_FromLinear) != 0 || (size.flags & DepthLevel::Flag_FromLinear) != 0 ||
                            above.kinds[DepthLevel::Raw].pTexture == nullptr;
    constexpr u32 kPyramidFlags = Flag_Pyramid | Flag_PyramidAtDraw | Flag_PyramidAtHalf;
    const bool makesPyramid = isHalf && (flags & kPyramidFlags) == kPyramidFlags;

    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExToLinearHalfQuat);
    u32 variation = GetReducedVariation(variations, isHalf, fromLinear, makesPyramid);
    DrawState state;
    record::LocalColorTarget rangeTarget;
    record::LocalBuffer targets;
    record::Size area;
    record::Initialize(state);
    state.flags = 0;
    state.colorMask = 0;
    u32 rangeMask = kColor2;
    if (drawsLinear) {
        targets.buffer.SetRenderTargetColor(0, &size.GetColorTarget());
        area = record::GetSize(size.GetColorTarget());
        state.colorMask = kColor0;
        rangeMask |= kColor0;
        variation += variations.GetOptionStride(kReducedOption_Linear);
    }
    state.depthTest = drawsRaw ? 1 : 0;
    state.depthWrite = drawsRaw ? 1 : 0;
    if (drawsRaw) {
        targets.buffer.SetRenderTargetDepth(&size.GetDepthTarget());
        area = record::GetSize(size.GetDepthTarget());
        state.depthFunc = static_cast<u8>(nn::gfx::DepthFunc::Always);
        variation += variations.GetOptionStride(kReducedOption_Raw);
    }
    const u8 ownRange = isHalf ? RangeLevel_Half : RangeLevel_Quarter;
    if ((drawsLinear || drawsRaw) && rangeLevel == ownRange && (flags & Flag_Grid) != 0) {
        const TextureFormat format = (flags & Flag_RangeFormat) != 0 ? TextureFormat::R32_Float : TextureFormat::R16_Float;
        size.pRange = &record::AllocateTexture(holder, MakeDesc("agl::utl::DepthBufferEx::HalfNld(Max)", format,
                                                                static_cast<u32>(area.width), static_cast<u32>(area.height)),
                                               TexturePlace::DepthRange);
        state.colorMask = rangeMask;
        rangeTarget.SetTexture(size.pRange);
        variation += variations.GetOptionStride(kReducedOption_MakesRange);
        targets.buffer.SetRenderTargetColor(2, &rangeTarget.Get());
    }
    targets.SetSize(area);

    const ShaderProgram& program = *variations.GetVariation(variation);
    record::BindProgram(program, holder);
    BindGrid(holder, program, NoSlot);
    u32 sampler = (drawFlags & Draw_SamplerB) != 0 ? DepthLevel::Sampler_B : DepthLevel::Sampler_A;
    if (!fromLinear && (options & Options_FirstSampler) != 0) sampler = 0;
    BindTexture(holder, program, 0, above.kinds[fromLinear ? DepthLevel::Linear : DepthLevel::Raw].samplers[sampler]);
    BindTexture(holder, program, 1, size.kinds[DepthLevel::Linear].samplers[DepthLevel::Sampler_A]);
    if (makesPyramid) BindImages(holder, program, pyramid.images, 2);
    record::Apply(state, holder);
    RenderBufferClearValues values = MakeClearValues(1.0f, 1.0f);
    for (auto& color : values.colors) std::copy_n(engine::pClearColor, 4, color);
    targets.Begin(holder, (drawsLinear ? 1u : 0u) | (drawsRaw ? 0x300u : 0u), 0, values);
    BindQuad(holder);
    DrawQuad(holder, true);
    record::PopTarget(holder);

    const bool isLate = (flags & Flag_BarrierLate) != 0 && (drawFlags & Draw_FromLinear) == 0;
    Barrier(holder, kFragmentsBefore | (isLate ? kTexturesAndLaterAfter : kTexturesAfter));
    if (makesPyramid) pyramid.state = DepthPyramid::State_AfterHalf;
}

void DepthBufferDraw::DrawSmallColor(DrawHolder& holder, bool fromQuarter, TextureSamplerData& small, const TextureData& target,
                                     bool byDepth) {
    constexpr s32 kOption_FromQuarter = 0;
    constexpr s32 kOption_ByDepth = 1;
    constexpr u32 kBlendTarget0 = 1u << 0;
    constexpr DrawStateBlend kBlend = {2, 7, 5, 1};
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = (options & Options_SmallOpaque) != 0 ? 0u : kBlendTarget0;
    state.colorMask = kColor0;
    state.blend[0].srcColor = kBlend.srcColor;
    state.blend[0].srcAlpha = kBlend.srcAlpha;
    state.blend[0].dstColor = kBlend.dstColor;
    state.blend[0].dstAlpha = kBlend.dstAlpha;
    record::Apply(state, holder);

    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExReducedBuffer);
    u32 variation = fromQuarter ? variations.GetOptionStride(kOption_FromQuarter) : 0u;
    if (byDepth && (options & Options_SmallPlain) == 0) variation += variations.GetOptionStride(kOption_ByDepth);
    const ShaderProgram& program = *variations.GetVariation(variation);

    record::LocalColorTarget color;
    color.SetTexture(&target);
    record::LocalBuffer targets;
    targets.buffer.SetRenderTargetColor(0, &color.Get());
    targets.SetSize(record::GetSize(color.Get()));
    RenderBufferClearValues values = MakeClearValues(0.0f, 1.0f);
    for (auto& clear : values.colors) std::copy_n(engine::pClearColor, 4, clear);
    targets.Begin(holder, 0, 0, values);

    record::BindProgram(program, holder);
    BindGrid(holder, program, NoSlot);
    const u32 above = fromQuarter ? 1 : 0;
    BindTexture(holder, program, 1, small);
    BindTexture(holder, program, 0, levels[above].kinds[DepthLevel::Linear].samplers[0]);
    BindTexture(holder, program, 2, levels[above + 1].kinds[DepthLevel::Linear].samplers[0]);
    BindQuad(holder);
    DrawQuad(holder, true);
    record::PopTarget(holder);
}

void DepthBufferDraw::Draw(DrawHolder& holder, u32 level, u32 drawFlags) {
    if ((drawFlags & (Draw_Linear | Draw_Raw)) == 0) return;
    if (level == 0) DrawLinear(holder, drawFlags);
    if (level == 1) DrawReduced(holder, drawFlags, true);
    if (level == 2) DrawReduced(holder, drawFlags, false);
}

u32 DepthBufferDraw::GetGridOption(const ShaderProgramVariations& variations) const {
    return (levels[0].flags & DepthLevel::Flag_GridOption) != 0 ? variations.GetOptionStride(kGridOption_Raw) : 0u;
}

void DepthBufferDraw::DispatchNearest(DrawHolder& holder, bool isZPrePass, bool readsTable) {
    constexpr u32 kNeeded = Flag_Grid | Flag_GridTwoSteps;
    if ((flags & kNeeded) != kNeeded || (gridFlags & GridFlag_Done) != 0) return;
    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExComputeOcclusion);
    const u32 variation = (variations.GetOptionStride(kGridOption_Kind) << (gridKind != 0 ? 1 : 0)) +
                          (variations.GetOptionStride(kGridOption_Step) << (isZPrePass ? 1 : 0)) + GetGridOption(variations);
    const ShaderProgram& program = *variations.GetVariation(variation);
    record::BindProgram(program, holder);
    BindGrid(holder, program, NoSlot);
    if (readsTable) {
        const u64* pTable = pHandleTables[GetBuffer().viewBlock.GetCurrentCopy()];
        record::ResolveProgram(program.state.lock, program);
        ForEachStage(program.pTextureLocations[0].location, [&](agl::ShaderStage stage, s32 slot) {
            nn::gfx::CommandBuffer(holder.pCommands).BindTexturesDeferred(static_cast<u32>(stage), slot, 1, pTable);
        });
    } else {
        BindTexture(holder, program, 0, levels[0].kinds[DepthLevel::Raw].samplers[DepthLevel::Sampler_A]);
    }
    DispatchCells(holder, static_cast<s32>((gridX + 1) * (gridY + 1)));
    gridFlags |= isZPrePass ? GridFlag_NearestZ : GridFlag_Nearest;
}

void DepthBufferDraw::DispatchNearestFromItem(DrawHolder& holder, bool readsTable, bool isZPrePass) {
    // DEVIATION(job-work-kept): a render job cannot dispatch; libs' jobs keep it for the list that calls them, and in a
    // job the game records it is dropped (nothing places it)
    if (JobWork::KeepGridDispatch(holder.pCommands, *this, isZPrePass, readsTable)) return;
    const u64 jobCommands = eng_jobs_current(nullptr);
    if (jobCommands != 0 && jobCommands == reinterpret_cast<uintptr_t>(holder.pCommands)) {
        OUNCE_DEVIATION(job-work-kept);
        return;
    }
    DispatchNearest(holder, isZPrePass, readsTable);
}

void DepthBufferDraw::ClearGrid(DrawHolder& holder) {
    const ShaderProgram& program = *record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExComputeOcclusion).pDefault;
    record::BindProgram(program, holder);
    BindGrid(holder, program, NoSlot);
    DispatchCells(holder, static_cast<s32>(gridX * gridY));
}

void DepthBufferDraw::GatherGrid(DrawHolder& holder) {
    if ((flags & Flag_Grid) == 0) return;
    const bool hasNearest = (gridFlags & GridFlag_Nearest) != 0;
    const bool hasRangeLevel = rangeLevel == RangeLevel_Half || rangeLevel == RangeLevel_Quarter;
    const void* pRange = levels[rangeLevel == RangeLevel_Quarter ? 2 : 1].pRange;
    const bool takesRange = hasRangeLevel && pRange != nullptr;
    Barrier(holder, kFragmentsBefore | kTexturesAfter);

    // On the compute queue the grid's steps go into the list of their own (endList), which waits for what the holder drew
    // so far; FinishGrid ends it
    DrawHolder* pList = &holder;
    if (gridOnCompute == 1) {
        constexpr u32 kComputeKind = 1;
        constexpr s32 kOwnNumber = -1;
        pList = reinterpret_cast<DrawHolder*>(endList);
        BeginComputeList(*pList, &holder, kComputeKind, 0, kOwnNumber);
        ListEvent event;
        nn::os::InitializeMutex(&event.mutex, true, 0);
        event.Begin();
        event.Signal(holder);
        event.Wait(*pList);
        gridFlags |= GridFlag_OnCompute;
        nn::os::FinalizeMutex(&event.mutex);
    }
    DrawHolder& list = *pList;

    const DepthBufferEx& buffer = GetBuffer();
    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExComputeOcclusion);
    const u32 step = variations.GetOptionStride(kGridOption_Step);
    const u32 kind = variations.GetOptionStride(kGridOption_Kind) << (gridKind != 0 ? 1 : 0);
    TextureSamplerData& raw = levels[0].kinds[DepthLevel::Raw].samplers[DepthLevel::Sampler_A];
    if ((flags & Flag_GridTwoSteps) != 0 && hasNearest) {
        const ShaderProgram& program = *variations.GetVariation(step * kGridStep_Nearest + kind + GetGridOption(variations));
        record::BindProgram(program, list);
        BindGrid(list, program, currentSlot);
        BindTexture(list, program, 0, raw);
        DispatchCells(list, static_cast<s32>((gridX + 1) * (gridY + 1)));
        if (buffer.workBlock.IsGpuWritten()) nn::gfx::CommandBuffer(list.pCommands).Barrier(kStorageBarrier);
    }

    u32 cellStep = takesRange ? kGridStep_FromRange : kGridStep_FromReduced;
    if (rangeLevel < 2 || rangeLevel > 4) cellStep = kGridStep_FromFull;
    u32 variation = step * cellStep + GetGridOption(variations);
    if ((flags & Flag_GridTwoSteps) != 0) variation += kind;
    if (gridLevel != 0) variation += variations.GetOptionStride(kGridOption_Level);
    {
        const ShaderProgram& program = *variations.GetVariation(variation);
        record::BindProgram(program, list);
        BindGrid(list, program, currentSlot);
        if (takesRange) {
            record::Sampler sampler(false);
            sampler.Set(const_cast<void*>(pRange));
            sampler.SetNearest();
            sampler.Bind(list, program, 0);
        } else {
            BindTexture(list, program, 0, raw);
        }
        DispatchCells(list, static_cast<s32>(gridX * gridY));
    }
    if (buffer.occlusionData[currentSlot].IsGpuWritten()) nn::gfx::CommandBuffer(list.pCommands).Barrier(kStorageBarrier);

    const ShaderProgram& program = *variations.GetVariation(step * kGridStep_End + GetGridOption(variations));
    record::BindProgram(program, list);
    BindGrid(list, program, currentSlot);
    nn::gfx::CommandBuffer(list.pCommands).Dispatch(1, 1, 1);
    gridFlags |= GridFlag_Done;
}

void DepthBufferDraw::DispatchEnd(DrawHolder& holder, bool hasXlu) {
    constexpr u32 kComputeKind = 1;
    constexpr s32 kOwnNumber = -1;
    if ((flags & Flag_EndGrid) == 0) return;

    // (the smallest size that has the depth)
    const auto find = [this](DepthLevel::KindIndex kind) {
        s32 found = -1;
        for (s32 i = 0; i < DepthLevel::Count; ++i) {
            if (levels[i].kinds[kind].pTexture != nullptr) found = i;
        }
        return found;
    };
    bool isRaw = true;
    s32 level = 0;
    if ((options & Options_EndFromRaw) == 0 && !hasXlu) {
        const s32 linear = find(DepthLevel::Linear);
        isRaw = linear < 0;
        level = isRaw ? nn::util::Max(find(DepthLevel::Raw), 0) : linear;
    }
    TextureSamplerData& depth = levels[level].kinds[isRaw ? DepthLevel::Raw : DepthLevel::Linear].samplers[DepthLevel::Sampler_A];

    DrawHolder* pList = &holder;
    if ((flags & Flag_EndOnCompute) != 0) {
        pList = reinterpret_cast<DrawHolder*>(endList);
        BeginComputeList(*pList, &holder, kComputeKind, 0, kOwnNumber);
        GpuEventManager& manager = GpuEventManager::Get();
        const u32 value = static_cast<u32>(GpuEventManager::TakeValue());
        const u16 event = static_cast<u16>(manager.TakeEvent());
        manager.Signal(holder, event, value);
        manager.Wait(*pList, event, value);
        gridFlags |= GridFlag_EndOnCompute;
    }
    DrawHolder& list = *pList;

    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::DepthBufferExAnalyzeDepth);
    const u32 variation = isRaw ? variations.GetOptionStride(kEndOption_FromRaw) : 0u;
    {
        const ShaderProgram& program = *variations.GetVariation(variation);
        record::BindProgram(program, list);
        BindGrid(list, program, NoSlot);
        BindTexture(list, program, 0, depth);
        nn::gfx::CommandBuffer(list.pCommands).Dispatch(static_cast<s32>(endGroups[0]), static_cast<s32>(endGroups[1]), 1);
    }
    if (depth.memory.pPool != nullptr) Barrier(list, kFragmentsBeforeAllAfter);
    const ShaderProgram& program = *variations.GetVariation(variations.GetOptionStride(kEndOption_Second) + variation);
    record::BindProgram(program, list);
    BindGrid(list, program, NoSlot);
    BindTexture(list, program, 0, depth);
    BindTexture(list, program, 1, levels[0].kinds[DepthLevel::Linear].samplers[DepthLevel::Sampler_A]);
    nn::gfx::CommandBuffer(list.pCommands).Dispatch(1, 1, 1);
}

void DepthBufferDraw::FinishList(DrawHolder& holder, u16 gridFlag) {
    if ((gridFlags & gridFlag) == 0) return;
    auto& list = reinterpret_cast<DrawHolder&>(endList);
    GpuEventManager& manager = GpuEventManager::Get();
    const u32 value = static_cast<u32>(GpuEventManager::TakeValue());
    const u16 event = static_cast<u16>(manager.TakeEvent());
    manager.Signal(list, event, value);
    manager.Wait(holder, event, value);
    EndComputeList(list);
    gridFlags &= static_cast<u16>(~gridFlag);
}

void DepthBufferDraw::FinishGrid(DrawHolder& holder) {
    for (DepthLevel& level : levels) record::FreeTexture(level.pRange);
    FinishList(holder, GridFlag_OnCompute);
}

void DepthBufferDraw::FinishEnd(DrawHolder& holder) { FinishList(holder, GridFlag_EndOnCompute); }

}  // namespace agl
