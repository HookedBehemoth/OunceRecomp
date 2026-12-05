// The depth of field's first version: its temporary textures and its passes.
#include <algorithm>
#include <cmath>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_PostPass.h"
#include "gsys/gsys_PostStage.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

constexpr s32 kProgramDepth = 77;
constexpr s32 kSlotLevel = 0;
constexpr s32 kSlotIndirect = 1;
constexpr s32 kSlotUnk560 = 2;
constexpr s32 kSlotUnk570 = 3;
constexpr s32 kSlotScale = 4;
constexpr s32 kSlotOffset = 5;
constexpr s32 kSlotDepthRange = 6;
constexpr s32 kSlotDepthMode = 7;
constexpr s32 kSlotTexel = 8;   // (the final picture: its sample offsets)
constexpr s32 kSlotVignetting = 9;
constexpr s32 kSlotVignettingScale = 10;
constexpr s32 kSlotVignettingOffset = 11;
constexpr s32 kSlotVignettingColor = 12;
constexpr s32 kSlotFarMulColor = 13;
constexpr u32 kTextureColor = 0;
constexpr u32 kTextureDepth = 1;
constexpr u32 kTextureBlur = 2;
constexpr u32 kTextureDepthMipmap = 3;
constexpr u32 kTextureIndirect = 4;
constexpr u8 kDepthFuncLess = 2;
constexpr u8 kDepthFuncGreater = 5;
constexpr u32 kColorMaskRgb = 7;
constexpr f32 kDegreeToRadian = 0.0174532924f;
constexpr u32 kVignettingBlendCount = 4;
constexpr u8 kVignettingBlendSources[kVignettingBlendCount] = {5, 5, 1, 10};
constexpr u8 kVignettingBlendDestinations[kVignettingBlendCount] = {6, 2, 3, 2};
constexpr u8 kBlendAdd = 1;
constexpr u8 kPoint = ShadowSamplerFilter::None;
constexpr u8 kLinear = ShadowSamplerFilter::Value1;
constexpr u32 kGraphicsFlag_L2Barrier = 1u << 1;
constexpr u32 kTextureBarrier = nn::gfx::BarrierBit_OrderFragments | nn::gfx::BarrierBit_InvalidateTexture;
constexpr u32 kFormatDefault = 1;
constexpr u32 kFormatColor = 0x1a;
constexpr u32 kFormatColorReduced = 0x23;   // what a kFormatColor target's blur takes for the reduced draw

u32 GetTargetHeight(const agl::RenderTarget& target) {
    // (a 2D array's height is taken as it is)
    return target.GetImageDimension() == 3 ? target.GetHeight() : Max1(target.GetHeight());
}

agl::TextureSamplerData& AsData(ShadowTextureSampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler); }
const agl::RegisteredTextureData& AsData(const ShadowTextureSampler& sampler) { return reinterpret_cast<const agl::RegisteredTextureData&>(sampler); }

void AllocTexture(agl::DrawHolder& holder, DofTexture* pTexture, const agl::DynamicTextureDesc& desc, engine::TexturePlace place) {
    void* pOld = pTexture->pTexture;
    agl::record::FreeTexture(pOld);
    pTexture->pTexture = nullptr;
    const agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, place);
    pTexture->pTexture = reinterpret_cast<agl::TextureData*>(const_cast<agl::DynamicTexture*>(&texture));
    AsData(pTexture->sampler).Show(texture);
}

void FreeTexture(DofTexture* pTexture) {
    void* pOld = pTexture->pTexture;
    agl::record::FreeTexture(pOld);
    pTexture->pTexture = nullptr;
}

void ShowInTarget(agl::RenderTarget& target, const agl::RegisteredTextureData& texture) {
    reinterpret_cast<agl::TargetData&>(target).Show(texture, 0, 0);
}

void SetUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const f32 (&values)[4]) {
    agl::record::SetConstant(holder, program, slot, values, sizeof values);
}
void SetUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, const nn::util::Float4& values) {
    agl::record::SetConstant(holder, program, slot, &values, sizeof values);
}

void BindSampler(agl::DrawHolder& holder, const agl::ShaderProgram& program, u32 slot, ShadowTextureSampler& sampler) {
    agl::record::BindTexture(holder, program, slot, reinterpret_cast<agl::TextureSampler&>(sampler));
}

void EndWithBarrier(agl::DrawHolder& holder, agl::RenderTarget& target) {
    constexpr u32 kTargetWrites = 2;
    agl::record::PopTarget(holder);
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(agl::record::GetShown(target).memory), {kTargetWrites});
}

/// The variations of one of agl's own programs
const agl::ShaderProgramVariations& GetPrograms(s32 index) {
    struct Programs {
        u8 reserved00[0x10] = {};
        const agl::ShaderProgram* const* ppPrograms = nullptr;   // +0x10
    };
    const auto& programs = **static_cast<const Programs* const*>(engine::GetAddresses().pAglPrograms);
    return *programs.ppPrograms[index]->pVariations;
}

/// The buffer draws to one texture, whose level the target shows
void SetTarget(DofViewParam* pParam, const ShadowTextureSampler& texture) {
    for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) pParam->buffer.SetRenderTargetColor(i, nullptr);
    pParam->buffer.SetRenderTargetDepth(nullptr);
    pParam->buffer.SetRenderTargetColor(0, &pParam->target);
    // (a sampler starts with its texture's view, as a texture does)
    ShowInTarget(pParam->target, AsData(texture));
}

void BeginBuffer(agl::DrawHolder& holder, const agl::RenderBuffer& buffer, u32 flags) {
    const s32 mode = *static_cast<const s32*>(engine::GetAddresses().pViewportMode);
    agl::Viewport viewport;
    viewport.bounds = agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), mode);
    agl::record::BeginTargets(holder, const_cast<agl::RenderBuffer&>(buffer), flags);
    agl::record::SetViewport(holder, viewport, buffer);
}

void BeginBuffer(agl::DrawHolder& holder, const agl::RenderBuffer& buffer) {
    BeginBuffer(holder, buffer, 0);
}

void EndBuffer(agl::DrawHolder& holder, const agl::RenderBuffer& buffer) {
    agl::record::PopTarget(holder);
    if (GetTargetTexture(*buffer.GetRenderTargetColor(0)).depthView.word10 == 0) return;
    const bool l2 = (GetGraphicsSystemFlags() & kGraphicsFlag_L2Barrier) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(l2 ? kTextureBarrier | nn::gfx::BarrierBit_InvalidateL2Cache : kTextureBarrier);
}

void SetDepthModeUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program) {
    f32 values[4] = {};
    DofFinalUniform::MakeDepthMode(values);
    SetUniform(holder, program, kSlotDepthMode, values);
}

/// The near blur's range of depths: none of it at the far end, all of it at the near end
void SetNearRangeUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    f32 values[4] = {};
    DofFinalUniform::MakeNearRange(values, draw);
    SetUniform(holder, program, kSlotDepthRange, values);
}

void SetColorMask(agl::DrawState* pState, u32 mask) {
    pState->colorMask = (pState->colorMask & ~0xfu) | mask;
}

/// (another blend: the state's own)
void SetVignettingBlend(agl::DrawState* pState, s32 blend) {
    if (static_cast<u32>(blend) >= kVignettingBlendCount) return;
    const u8 source = kVignettingBlendSources[blend];
    const u8 destination = kVignettingBlendDestinations[blend];
    agl::DrawStateBlend& target = pState->blend[0];
    target.srcColor = target.srcAlpha = source;
    target.dstColor = target.dstAlpha = destination;
    target.colorEquation = target.alphaEquation = kBlendAdd;
}

/// Only what is behind the far blur's edge, or before the near blur's, when one of them is all that blurs
agl::DrawState MakeFinalState(const DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    const bool isFar = context.farEnable.ref() == 1;
    const bool isNear = context.nearEnable.ref() == 1;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    const bool isOneSided = isFar ? !isNear : isNear && context.depthBlur.ref() != 1;
    if (isOneSided && context.enableVignettingBlur.ref() != 1) {
        state.depthTest = 1;
        state.depthFunc = (draw.flagC == 1) == isFar ? kDepthFuncGreater : kDepthFuncLess;
    }
    SetColorMask(&state, kColorMaskRgb);
    return state;
}

}  // namespace

void DofStage::AllocFinalTextures(agl::DrawHolder& holder, const DofDraw& draw, const DofContext& context) {
    const agl::RenderTarget& color = *draw.pBuffer->GetRenderTargetColor(0);
    const u32 width = Max1(color.GetWidth());
    const u32 height = GetTargetHeight(color);
    DofViewParam& param = pViewParams[draw.view < viewParamCount ? draw.view : 0];
    const f32 level = context.level.ref();

    agl::DynamicTextureDesc desc;
    desc.pName = "dof_blur_mipmap";
    desc.format = this->context.enableReduceDraw.ref() == 1 && color.GetFormat() == kFormatColor ? kFormatColorReduced : color.GetFormat();
    if (context.IsIndirectFromFull()) {
        desc.width = width;
        desc.height = height;
        desc.mipLevels = static_cast<u32>(std::ceil(level)) + 1;
    } else {
        desc.width = static_cast<u32>(context.scaleX * static_cast<f32>(width) * context.scale);
        desc.height = static_cast<u32>(context.scale * (context.scaleY * static_cast<f32>(height)));
        desc.mipLevels = static_cast<u32>(std::max(static_cast<s32>(std::ceil(level)), 1));
    }
    AllocTexture(holder, &param.blurMipmap, desc, engine::TexturePlace::DofBlur);

    if (context.IsBlurWeightUsed()) {
        desc.pName = "dof_blur_mipmap_weight";
        desc.format = kFormatDefault;
        AllocTexture(holder, &param.blurWeight, desc, engine::TexturePlace::DofWeight);
    }

    if (context.IsDepthBlurUsed()) {
        const u32 levels = static_cast<u32>(std::ceil(context.depthBlurAdd.ref()));
        desc.pName = "dof_depth_mipmap";
        desc.format = kFormatDefault;
        desc.width = width / 2;
        desc.height = height / 2;
        desc.mipLevels = context.IsBlurWeightUsed() && levels + 1 < 3 ? levels + 2 : levels + 1;
        AllocTexture(holder, &param.depthMipmap, desc, engine::TexturePlace::DofDepth);
    }
}

void DofStage::SetTexelUniform(agl::DrawHolder& holder, const agl::ShaderProgram& program, const ShadowTextureSampler& sampler,
                               u32 level) const {
    const f32 values[4] = {0.5f / GetLevelWidth(sampler, level) * texelScale, 0.5f / GetLevelHeight(sampler, level) * texelScale,
                           0.0f, 0.0f};
    SetUniform(holder, program, kSlotTexel, values);
}

void DofStage::DrawDepthMipmap(agl::DrawHolder& holder, DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    if (!context.IsDepthBlurUsed()) return;
    DofViewParam& param = *draw.pParam;
    ShadowTextureSampler& depth = param.depthMipmap.sampler;
    draw.pass = DofDraw::Pass_DepthMipmap;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask = (state.colorMask & ~0xfu) | 1;
    agl::record::Apply(holder, state);

    // The first level: how near each depth is
    SetTarget(&param, depth);
    depth.SetFilter(kLinear, kLinear, kLinear);
    const agl::ShaderProgram* pProgram = GetPrograms(kProgramDepth).GetVariation(draw.flagA);
    agl::record::BindProgram(holder, *pProgram);
    SetNearRangeUniform(holder, *pProgram, draw);
    SetDepthModeUniform(holder, *pProgram);
    BindSampler(holder, *pProgram, kTextureDepth, param.texture);
    SetTexelUniform(holder, *pProgram, depth, 0);
    param.buffer.SetMipLevel(0);
    BeginBuffer(holder, param.buffer);
    DrawMesh(holder, draw);
    EndBuffer(holder, param.buffer);

    // Each other level from the one before
    pProgram = context.pDepthMipmapProgram;
    agl::record::BindProgram(holder, *pProgram);
    for (u32 level = 1; level < depth.view.info.mipCount; ++level) {
        const f32 source = static_cast<f32>(level - 1);
        depth.SetLod(source, source, 0.0f);
        BindSampler(holder, *pProgram, kTextureDepth, depth);
        SetTexelUniform(holder, *pProgram, depth, level);
        param.buffer.SetMipLevel(level);
        BeginBuffer(holder, param.buffer);
        DrawMesh(holder, draw);
        EndBuffer(holder, param.buffer);
    }

    const f32 lod = context.depthBlurAdd.ref();
    depth.SetLod(lod, lod, 0.0f);
    depth.SetFilter(kLinear, kLinear, kLinear);
}

void DrawScreenQuad(agl::DrawHolder& holder) {
    const auto& arrays = **static_cast<const agl::PrimitiveShapeVertexArrays* const*>(engine::GetAddresses().pPrimitiveVertexArrays);
    const auto& meshes = **static_cast<const agl::PrimitiveShapeMeshes* const*>(engine::GetAddresses().pPrimitiveMeshes);
    const auto& quad = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
    agl::record::BindVertexStates(holder, arrays.screenQuad);
    agl::record::BindVertexBuffers(holder, arrays.screenQuad);
    agl::record::DrawIndices(holder, quad, quad.primitive, 1);
}

void DrawFullTexture(agl::DrawHolder& holder, ShadowTextureSampler& texture, const TextureDrawArg& arg) {
    constexpr s32 kProgramTexture = 9;
    constexpr u32 kOption_Type = 0;
    constexpr u32 kOption_Full = 2;
    const agl::ShaderProgramVariations& variations = GetPrograms(kProgramTexture);
    const u32 index = (arg.type == 1 ? variations.GetOptionStride(kOption_Type) : 0u) + variations.GetOptionStride(kOption_Full);
    const agl::ShaderProgram& program = *variations.GetVariation(index);
    agl::record::BindProgram(holder, program);
    BindSampler(holder, program, 0, texture);
    DrawScreenQuad(holder);
}

void DofStage::DrawMesh(agl::DrawHolder& holder, const DofDraw& draw) const {
    const DofContext& drawContext = *draw.pContext;
    const bool isShaped = drawContext.enableVignettingBlur.ref() == 1;
    u32 shape = 0;
    switch (draw.pass) {
    case DofDraw::Pass_Vignetting:
        if (drawContext.enableVignettingColor.ref() == 1 && isShaped && drawContext.enableVignetting2Shape.ref() == 1) shape = 1;
        break;
    case DofDraw::Pass_FirstMipmap:
    case DofDraw::Pass_Final:
        if (isShaped) break;
        [[fallthrough]];
    default:
        DrawScreenQuad(holder);
        return;
    }
    const u32 type = static_cast<u32>(drawContext.vignettingShapes[shape].type);
    const Mesh& mesh = meshes[type < MeshCount ? type : 0u];
    agl::record::BindVertexStates(holder, mesh.vertices);
    agl::record::BindVertexBuffers(holder, mesh.vertices);
    agl::record::DrawIndices(holder, mesh.indices, mesh.indices.primitive, 1);
}

void DofStage::BindVignetting(agl::DrawHolder& holder, const DofDraw& draw, const agl::ShaderProgram& program) {
    constexpr f32 kLeastSize = 0.001f;
    constexpr f32 kSmooth = 1.1f;
    const DofContext& context = *draw.pContext;
    const DofVignettingShape* pShape = &context.vignettingShapes[0];
    bool isBlurred = draw.pass == DofDraw::Pass_FirstMipmap;
    if (draw.pass == DofDraw::Pass_Vignetting) {
        if (context.enableVignettingColor.ref() == 1 && context.enableVignettingBlur.ref() == 1 && context.enableVignetting2Shape.ref() == 1) {
            pShape = &context.vignettingShapes[1];
        }
    } else if (draw.pass == DofDraw::Pass_Final) {
        isBlurred = context.IsBlurUsed();
    }

    const f32 width = std::max(pShape->unk58.x, kLeastSize);
    const f32 height = std::max(pShape->unk58.y, kLeastSize);
    const f32 inner = std::clamp(1.0f - pShape->unk38.x, 0.0f, 1.0f);
    const f32 offset = std::max(std::fabs(pShape->unk78.x), std::fabs(pShape->unk78.y));
    const f32 edges[4] = {isBlurred ? 0.0f : inner, inner, std::fma(1.0f - inner, pShape->unk38.y, inner),
                          std::fma(1.0f / std::min(width, height), kSmooth, offset)};
    SetUniform(holder, program, kSlotVignetting, edges);

    f32 aspectX = 1.0f;
    f32 aspectY = 1.0f;
    if (pShape->type == 0) {
        const f32 diagonal = std::sqrt(static_cast<f32>(draw.width * draw.width + draw.height * draw.height));
        aspectX = diagonal / static_cast<f32>(draw.width);
        aspectY = diagonal / static_cast<f32>(draw.height);
    }
    SetDepthModeUniform(holder, program);
    const f32 scale[4] = {width * aspectX, height * aspectY, std::clamp(context.vignettingBlur.ref(), 0.0f, 1.0f), 0.0f};
    SetUniform(holder, program, kSlotVignettingScale, scale);
    SetUniform(holder, program, kSlotVignettingColor, context.vignettingColor.ref());
    const f32 place[4] = {pShape->unk78.x, pShape->unk78.y, 0.0f, 0.0f};
    SetUniform(holder, program, kSlotVignettingOffset, place);
}

/// One level of the blur's texture instead of the picture
void DofStage::DrawLevel(agl::DrawHolder& holder, const DofDraw& draw) {
    constexpr s32 kProgramTexture = 9;
    constexpr u32 kSlotMipLevel = 3;
    BeginBuffer(holder, *draw.pBuffer);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask |= 0xf;
    agl::record::Apply(holder, state);

    const agl::ShaderProgramVariations& variations = GetPrograms(kProgramTexture);
    const agl::ShaderProgram& program = variations.pPrograms[variations.count >= 2 ? 1 : 0];
    agl::record::BindProgram(holder, program);
    const f32 level = draw.pContext->level.ref() - 1.0f;
    agl::record::SetConstant(holder, program, kSlotMipLevel, &level, sizeof level);
    const f32 scale[2] = {2.0f, 2.0f};
    const f32 position[2] = {};
    const s32 mode = *static_cast<const s32*>(engine::GetAddresses().pViewportMode);
    agl::Viewport viewport;
    viewport.bounds = agl::CalcViewportBounds(draw.pBuffer->GetVirtualWidth(), draw.pBuffer->GetVirtualHeight(), mode);
    agl::record::TextureDraw texture;
    texture.pSampler = &AsData(draw.pParam->blurMipmap.sampler);
    texture.pViewport = &viewport;
    texture.pScale = scale;
    texture.pPosition = position;
    agl::record::DrawTexture(holder, program, texture);
    agl::record::PopTarget(holder);
}

void DofStage::DrawFullMipmap(agl::DrawHolder& holder, DofViewParam& param) {
    param.buffer.SetMipLevel(0);
    BeginBuffer(holder, param.buffer, 1);
    param.color.SetFilter(kLinear, kLinear, kPoint);
    const TextureDrawArg argument;
    DrawFullTexture(holder, param.color, argument);
    EndWithBarrier(holder, param.target);
}

void DofStage::BindFirstMipmap(agl::DrawHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    DofViewParam& param = *draw.pParam;
    param.color.SetFilter(kPoint, kPoint, kPoint);
    param.texture.SetFilter(kPoint, kPoint, kPoint);
    if (context.IsDepthBlurUsed()) {
        ShadowTextureSampler& depth = param.depthMipmap.sampler;
        const f32 lod = static_cast<f32>(depth.view.info.mipCount - 1u);
        depth.SetLod(lod, lod, 0.0f);
        BindSampler(holder, program, kTextureDepthMipmap, depth);
    }
    const bool isLinear = draw.flagA != 0;
    const f32 range[4] = {isLinear ? draw.farZ - draw.nearZ : 1.0f / draw.nearZ,
                          isLinear ? draw.nearZ : (1.0f - draw.nearZ / draw.farZ) / draw.nearZ,
                          std::min(context.start.ref(), context.end.ref()), std::max(context.farStart.ref(), context.farEnd.ref())};
    SetUniform(holder, program, kSlotDepthRange, range);
    const f32 width = GetLevelWidth(param.color, 0);
    const f32 height = GetLevelHeight(param.color, 0);
    const f32 size[4] = {1.0f / width, 1.0f / height, width, height};
    SetUniform(holder, program, kSlotTexel, size);
    if (context.enableVignettingBlur.ref() == 1) BindVignetting(holder, draw, program);
}

void DofStage::DrawBlurMipmap(agl::DrawHolder& holder, DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    DofViewParam& param = *draw.pParam;
    ShadowTextureSampler& blur = param.blurMipmap.sampler;
    ShadowTextureSampler& weight = param.blurWeight.sampler;
    const bool isFull = context.IsIndirectFromFull();
    const bool useWeight = context.IsBlurWeightUsed();
    draw.pass = DofDraw::Pass_Mipmap;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    state.colorMask = (state.colorMask & ~0xfu) | 7 | static_cast<u32>(this->context.enableReduceDraw.ref()) << 3;
    agl::record::Apply(holder, state);

    SetTarget(&param, blur);
    agl::record::LocalColorTarget weightTarget;
    const agl::ShaderProgram* pProgram = context.pMipmapProgram;
    agl::record::BindProgram(holder, *pProgram);
    blur.SetFilter(kLinear, kLinear, kLinear);
    weight.SetFilter(kLinear, kLinear, kLinear);
    const u32 levelCount = blur.view.info.mipCount;
    for (u32 level = 0; level < levelCount; ++level) {
        if (level == 0 && isFull) {
            DrawFullMipmap(holder, param);
            agl::record::BindProgram(holder, *pProgram);
            continue;
        }
        if (level == 0) {
            if (useWeight) {
                ShowInTarget(weightTarget.Get(), AsData(weight));
                param.buffer.SetRenderTargetColor(1, &weightTarget.Get());
                draw.pass = DofDraw::Pass_FirstMipmap;
                pProgram = context.pFirstMipmapPrograms[draw.flagA];
                agl::record::BindProgram(holder, *pProgram);
                BindFirstMipmap(holder, *pProgram, draw);
            } else {
                SetTexelUniform(holder, *pProgram, param.color, 0);
            }
            BindSampler(holder, *pProgram, kTextureColor, param.color);
            BindSampler(holder, *pProgram, kTextureDepth, param.texture);
        } else {
            if (useWeight && level == 1) {
                draw.pass = DofDraw::Pass_Mipmap;
                pProgram = context.pMipmapProgram;
                agl::record::BindProgram(holder, *pProgram);
                param.depthMipmap.sampler.SetLod(context.depthBlurAdd.ref(), context.depthBlurAdd.ref(), 0.0f);
            }
            const f32 source = static_cast<f32>(level - 1);
            blur.SetLod(source, source, 0.0f);
            BindSampler(holder, *pProgram, kTextureColor, blur);
            if (useWeight) {
                weight.SetLod(source, source, 0.0f);
                BindSampler(holder, *pProgram, kTextureDepth, weight);
                // (a whole texel of the level it reads)
                const f32 values[4] = {1.0f / GetLevelWidth(blur, level - 1) * texelScale,
                                       1.0f / GetLevelHeight(blur, level - 1) * texelScale, 0.0f, 0.0f};
                SetUniform(holder, *pProgram, kSlotTexel, values);
            } else {
                SetTexelUniform(holder, *pProgram, blur, level);
            }
        }
        SetDepthModeUniform(holder, *pProgram);
        if (useWeight) weightTarget.Get().SetMipLevel(level);
        param.buffer.SetMipLevel(level);
        BeginBuffer(holder, param.buffer);
        DrawMesh(holder, draw);
        EndBuffer(holder, param.buffer);
    }

    blur.SetFilter(kLinear, kLinear, ShadowSamplerFilter::MipLinear);
    blur.SetLod(0.0f, static_cast<f32>(levelCount) - 1.0f, 0.0f);
}

void DofStage::BeginReducedDraw(agl::DrawHolder& holder, const DofDraw& draw, const agl::DrawState& finalState) {
    DofViewParam& param = *draw.pParam;
    ShadowTextureSampler& blur = param.blurMipmap.sampler;
    param.buffer.SetRenderTargetColor(0, &param.target);
    ShowInTarget(param.target, AsData(blur));
    // A blur as large as the target: its second level
    const bool isTargetSize = static_cast<f32>(draw.width) == GetLevelWidth(blur, 0) && static_cast<f32>(draw.height) == GetLevelHeight(blur, 0);
    const u32 level = isTargetSize ? 1 : 0;
    AsData(param.final).Show(AsData(static_cast<const ShadowTextureSampler&>(blur)));
    param.final.SetFilter(kLinear, kLinear, kLinear);
    param.final.SetLod(static_cast<f32>(level), static_cast<f32>(level), 0.0f);
    param.buffer.SetMipLevel(level);
    BeginBuffer(holder, param.buffer);
    agl::DrawState state = finalState;
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask |= 0xf;
    agl::record::Apply(holder, state);
}

void DofStage::EndReducedDraw(agl::DrawHolder& holder, const DofDraw& draw, const agl::DrawState& finalState) {
    DofDraw upsample = draw;
    upsample.pass = DofDraw::Pass_Upsample;
    agl::record::ApplyDepth(holder, finalState);
    agl::record::ApplyBlend(holder, finalState);
    agl::record::ApplyColorMask(holder, finalState);
    EndWithBarrier(holder, draw.pParam->target);
    BeginBuffer(holder, *draw.pBuffer);
    const agl::ShaderProgram& program = *draw.pContext->pUpsampleProgram;
    agl::record::BindProgram(holder, program);
    f32 range[4];
    DofFinalUniform::MakeRange(range, draw);
    const f32 edges[4] = {0.0f, 0.0f, range[2], range[3]};
    SetUniform(holder, program, kSlotDepthRange, edges);
    SetDepthModeUniform(holder, program);
    BindSampler(holder, program, kTextureColor, draw.pParam->final);
    DrawMesh(holder, upsample);
}

const agl::ShaderProgram& DofStage::GetFinalProgram(const DofDraw& draw) const {
    const DofContext& drawContext = *draw.pContext;
    if (finalType == FinalType_1) return *drawContext.pFinalPrograms1[draw.flagA];
    return *(context.IsIndirectUsed() ? drawContext.pFinalIndirectPrograms : drawContext.pFinalPrograms)[draw.flagA];
}

void DofStage::BindIndirect(agl::DrawHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    DofContext& drawContext = *draw.pContext;
    const f32 pixelWidth = 1.0f / static_cast<f32>(draw.width);
    BindSampler(holder, program, kTextureIndirect, indirectTexture);
    drawContext.indirectUniform.x = pixelWidth;
    drawContext.indirectUniform.y = 1.0f / static_cast<f32>(draw.height);
    drawContext.indirectUniform.z = 1.0f / (pixelWidth * static_cast<f32>(draw.height));
    drawContext.indirectUniform.w = drawContext.indirectScale.ref();
    SetUniform(holder, program, kSlotIndirect, drawContext.indirectUniform);
    SetUniform(holder, program, kSlotUnk570, drawContext.unk570);
}

void DofStage::BindFinal(agl::DrawHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    const DofContext& drawContext = *draw.pContext;
    DofViewParam& param = *draw.pParam;
    const DofFinalUniform uniform = DofFinalUniform::Make(draw);
    SetUniform(holder, program, kSlotLevel, uniform.level);

    const f32 pixelWidth = 1.0f / static_cast<f32>(draw.width);
    const f32 pixelHeight = 1.0f / static_cast<f32>(draw.height);
    const f32 x = std::cos(sampleAngle * kDegreeToRadian) * sampleRadius;
    const f32 y = std::sin(sampleAngle * kDegreeToRadian) * sampleRadius;
    const f32 offsets[4] = {pixelWidth * x, pixelHeight * y, -(y * pixelWidth), pixelHeight * x};
    SetUniform(holder, program, kSlotTexel, offsets);
    SetUniform(holder, program, kSlotDepthRange, uniform.range);
    SetUniform(holder, program, kSlotDepthMode, uniform.depthMode);
    SetUniform(holder, program, kSlotScale, uniform.scale);
    SetUniform(holder, program, kSlotOffset, uniform.offset);
    SetUniform(holder, program, kSlotFarMulColor, drawContext.farMulColor.ref());

    BindSampler(holder, program, kTextureBlur, param.blurMipmap.sampler);
    if (drawContext.IsDepthBlurUsed()) BindSampler(holder, program, kTextureDepthMipmap, param.depthMipmap.sampler);
    BindSampler(holder, program, kTextureDepth, param.texture);
    if (drawContext.IsIndirectUsed()) BindIndirect(holder, program, draw);
    if (drawContext.IsIndirectUsed() || context.unk584 != 0) {
        const f32 values[4] = {drawContext.unk560[0], drawContext.unk560[1], drawContext.unk560[2], unk8d8};
        SetUniform(holder, program, kSlotUnk560, values);
    }
    if (drawContext.enableVignettingBlur.ref() == 1) BindVignetting(holder, draw, program);
}

void DofStage::DrawBlur(agl::DrawHolder& holder, DofDraw& draw) {
    if (finalType == FinalType_Level) {
        DrawLevel(holder, draw);
        return;
    }
    draw.pass = DofDraw::Pass_Final;
    const agl::DrawState state = MakeFinalState(draw);
    const bool isReduced = context.enableReduceDraw.ref() == 1;
    if (isReduced) {
        BeginReducedDraw(holder, draw, state);
    } else {
        BeginBuffer(holder, *draw.pBuffer);
        agl::record::Apply(holder, state);
    }
    const agl::ShaderProgram& program = GetFinalProgram(draw);
    agl::record::BindProgram(holder, program);
    BindFinal(holder, program, draw);
    DrawMesh(holder, draw);
    if (isReduced) EndReducedDraw(holder, draw, state);
    agl::record::PopTarget(holder);
}

void DofStage::DrawVignetting(agl::DrawHolder& holder, DofDraw& draw) {
    const DofContext& drawContext = *draw.pContext;
    const s32 blend = drawContext.vignettingBlend.ref();
    // (the final picture has drawn it)
    if (drawContext.enableVignettingBlur.ref() == 1 && drawContext.enableVignetting2Shape.ref() != 1 && blend == 0 &&
        drawContext.level.ref() > 0.0f) {
        return;
    }
    draw.pass = DofDraw::Pass_Vignetting;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    SetColorMask(&state, kColorMaskRgb);
    SetVignettingBlend(&state, blend);
    agl::record::Apply(holder, state);
    BeginBuffer(holder, *draw.pBuffer);
    const agl::ShaderProgram& program = *drawContext.pVignettingProgram;
    agl::record::BindProgram(holder, program);
    BindVignetting(holder, draw, program);
    DrawMesh(holder, draw);
    agl::record::PopTarget(holder);
}

void DofStage::FreeFinalTextures(u32 view) {
    DofViewParam& param = pViewParams[view < viewParamCount ? view : 0];
    FreeTexture(&param.blurMipmap);
    FreeTexture(&param.blurWeight);
    FreeTexture(&param.depthMipmap);
}

void DofStage::DrawFinal(agl::DrawHolder& holder, DofDraw& draw) {
    const DofContext& context = *ppContexts[(contextMask & draw.view) < contextCount ? contextMask & draw.view : 0];
    if (IsFinalUsed(context)) {
        AllocFinalTextures(holder, draw, context);
        DrawDepthMipmap(holder, draw);
        DrawBlurMipmap(holder, draw);
        DrawBlur(holder, draw);
        FreeFinalTextures(draw.view);
    }
    if (context.enableVignettingColor.ref() == 1) DrawVignetting(holder, draw);
}

}  // namespace gsys
