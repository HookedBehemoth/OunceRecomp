// The depth of field's first version: its temporary textures and its passes.
#include <algorithm>
#include <cmath>

#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "gsys/gsys_PostPass.h"
#include "gsys/gsys_PostStage.h"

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
constexpr f32 kMinDepthRange = 0.1f;
constexpr u8 kPoint = ShadowSamplerFilter::None;
constexpr u8 kLinear = ShadowSamplerFilter::Value1;
constexpr u32 kGraphicsFlag_L2Barrier = 1u << 1;
constexpr u32 kTextureBarrier = nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture;
constexpr u32 kFormatDefault = 1;
constexpr u32 kFormatColor = 0x1a;
constexpr u32 kFormatColorReduced = 0x23;   // what a kFormatColor target's blur takes for the reduced draw

u32 GetTargetHeight(const agl::RenderTarget& target) {
    // (a 2D array's height is taken as it is)
    return target.GetImageDimension() == 3 ? target.GetHeight() : Max1(target.GetHeight());
}

void AllocTexture(agl::JobHolder& holder, DofTexture* pTexture, const agl::DynamicTextureDesc& desc) {
    if (pTexture->pTexture != nullptr) agl::FreeDynamicTexture(agl::GetDynamicTextureAllocator(), pTexture->pTexture);
    pTexture->pTexture = nullptr;
    pTexture->pTexture = agl::AllocDynamicTexture(agl::GetDynamicTextureAllocator(), holder, desc, 1);
    pTexture->sampler.ApplyTextureData(*pTexture->pTexture);
}

void FreeTexture(DofTexture* pTexture) {
    if (pTexture->pTexture != nullptr) agl::FreeDynamicTexture(agl::GetDynamicTextureAllocator(), pTexture->pTexture);
    pTexture->pTexture = nullptr;
}

/// The buffer draws to one texture, whose level the target shows
void SetTarget(DofViewParam* pParam, const ShadowTextureSampler& texture) {
    for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) pParam->buffer.SetRenderTargetColor(i, nullptr);
    pParam->buffer.SetRenderTargetDepth(nullptr);
    pParam->buffer.SetRenderTargetColor(0, &pParam->target);
    // (a sampler starts with its texture's view, as a texture does)
    pParam->target.ApplyTextureData(reinterpret_cast<const agl::TextureData*>(&texture), 0, 0);
}

void BeginBuffer(agl::JobHolder& holder, const agl::RenderBuffer& buffer) {
    agl::Viewport viewport;
    viewport.bounds = agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), agl::GetViewportMode());
    buffer.Begin(holder, 0);
    agl::ApplyViewportScissor(viewport, holder, buffer);
}

void EndBuffer(agl::JobHolder& holder, const agl::RenderBuffer& buffer) {
    buffer.End(holder);
    if (GetTargetTexture(*buffer.GetRenderTargetColor(0)).depthView.word10 == 0) return;
    const bool l2 = (GetGraphicsSystemFlags() & kGraphicsFlag_L2Barrier) != 0;
    holder.commandBuffer.Barrier(l2 ? kTextureBarrier | nvn::BarrierBits_InvalidateL2Cache : kTextureBarrier);
}

/// Where a program samples depths: from the clip space, and which half of it
void SetDepthModeUniform(agl::JobHolder& holder, const agl::ShaderProgram& program) {
    const u32 mode = agl::GetGraphicsDepthMode();
    const f32 values[4] = {mode == 0 ? -1.0f : 0.0f, mode < 2 ? 1.0f : 0.0f, 0.0f, 0.0f};
    program.SetUniformVec4(holder, kSlotDepthMode, values);
}

/// A depth's weight is depth * scale + offset
struct DepthWeight {
    f32 scale = 0.0f;
    f32 offset = 0.0f;
};

/// From no weight at `zero` to all of it at `one`; depths are fractions of the range for a linear depth
DepthWeight MakeDepthWeight(const DofDraw& draw, f32 zero, f32 one) {
    const f32 range = draw.farZ - draw.nearZ;
    const bool isLinear = draw.flagA == 1;
    DepthWeight weight;
    weight.scale = (isLinear ? range : 1.0f) / (one - zero);
    weight.offset = -((isLinear ? (zero - draw.nearZ) / range : zero) * weight.scale);
    return weight;
}

/// More with the distance
DepthWeight MakeFarWeight(const DofDraw& draw, f32 a, f32 b) {
    const f32 first = std::min(a, b);
    f32 last = std::max(a, b);
    if (last - first < kMinDepthRange) last += kMinDepthRange;
    return MakeDepthWeight(draw, first, last);
}

/// Less with the distance
DepthWeight MakeNearWeight(const DofDraw& draw, f32 a, f32 b) {
    const f32 first = std::min(a, b);
    f32 last = std::max(a, b);
    if (last - first < kMinDepthRange) last += kMinDepthRange;
    return MakeDepthWeight(draw, last, first);
}

/// The depth buffer's value of a distance
f32 CalcClipDepth(const DofDraw& draw, f32 z) {
    const f32 n = draw.nearZ;
    const f32 f = draw.farZ;
    const u32 mode = agl::GetGraphicsDepthMode();
    if (draw.flagB == 1) {
        if (mode == 0) return (z * (f + n) - n * (f + f)) / (z * (n - f));
        return mode == 1 ? n * (z - f) / (z * (n - f)) : 0.0f;
    }
    if (mode == 0) return (z - f) / (n - f) * 2.0f - 1.0f;
    return mode == 1 ? (z - f) / (n - f) : 0.0f;
}

/// The near blur's range of depths: none of it at the far end, all of it at the near end
void SetNearRangeUniform(agl::JobHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    const DepthWeight weight = MakeNearWeight(draw, draw.pContext->farStart.ref(), draw.pContext->farEnd.ref());
    const f32 values[4] = {1.0f / draw.nearZ, (1.0f - draw.nearZ / draw.farZ) / draw.nearZ, weight.scale, weight.offset};
    program.SetUniformVec4(holder, kSlotDepthRange, values);
}

/// The range of depths the final picture blurs, and the depths of its edges
void SetFinalRangeUniform(agl::JobHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    f32 nearDepth = 0.0f;
    if (context.nearEnable.ref() != 0) nearDepth = CalcClipDepth(draw, std::max(context.farStart.ref(), context.farEnd.ref()));
    const f32 values[4] = {1.0f / draw.nearZ, (1.0f - draw.nearZ / draw.farZ) / draw.nearZ,
                           CalcClipDepth(draw, std::min(context.start.ref(), context.end.ref())), nearDepth};
    program.SetUniformVec4(holder, kSlotDepthRange, values);
}

/// The weights of the far blur, the near blur and the color control's two ranges
void SetWeightUniforms(agl::JobHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    const DepthWeight farWeight = MakeFarWeight(draw, context.start.ref(), context.end.ref());
    DepthWeight nearWeight;
    DepthWeight color;
    DepthWeight reverse;
    if (context.nearEnable.ref() == 1) nearWeight = MakeNearWeight(draw, context.farStart.ref(), context.farEnd.ref());
    if (context.enableColorControl.ref() == 1) {
        const nn::util::Float4& depth = context.colorCtrlDepth.ref();
        color = MakeFarWeight(draw, depth.x, depth.y);
        if (context.enableColorReverse.ref() == 1) {
            // (the difference is never above 0: the engine always moves the first)
            reverse = MakeDepthWeight(draw, std::max(depth.z, depth.w), std::min(depth.z, depth.w) + kMinDepthRange);
        } else {
            reverse.scale = 1.0f;
            reverse.offset = 1.0f;
        }
    }
    const f32 scales[4] = {farWeight.scale, nearWeight.scale, color.scale, reverse.scale};
    const f32 offsets[4] = {farWeight.offset, nearWeight.offset, color.offset, reverse.offset};
    program.SetUniformVec4(holder, kSlotScale, scales);
    program.SetUniformVec4(holder, kSlotOffset, offsets);
}

void SetColorMask(agl::DrawState* pState, u32 mask) {
    pState->colorMask = (pState->colorMask & ~0xfu) | mask;
}

/// (another blend: the state's own)
void SetVignettingBlend(agl::DrawState* pState, s32 blend) {
    if (static_cast<u32>(blend) >= kVignettingBlendCount) return;
    const u8 source = kVignettingBlendSources[blend];
    const u8 destination = kVignettingBlendDestinations[blend];
    pState->unk28 = static_cast<u16>(source << 8 | source);
    pState->unk2a = destination;
    pState->unk2b = destination;
    pState->unk2c[0] = kBlendAdd;
    pState->unk2c[1] = kBlendAdd;
}

/// Only what is behind the far blur's edge, or before the near blur's, when one of them is all that blurs
agl::DrawState MakeFinalState(const DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    const bool isFar = context.farEnable.ref() == 1;
    const bool isNear = context.nearEnable.ref() == 1;
    agl::DrawState state;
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

bool DofContext::IsIndirectFromFull() const {
    return IsIndirectUsed() && (std::floor(level.ref()) == 0.0f || enableIndirectFromFull.ref() == 1);
}

bool DofStage::IsFinalUsed(const DofContext& context) {
    const bool isEnabled = context.nearEnable.ref() == 1 || context.farEnable.ref() == 1 || context.enableVignettingBlur.ref() == 1;
    return isEnabled && (context.level.ref() > 0.0f || context.IsIndirectFromFull());
}

void DofStage::AllocFinalTextures(agl::JobHolder& holder, const DofDraw& draw, const DofContext& context) {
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
    AllocTexture(holder, &param.blurMipmap, desc);

    if (context.IsBlurWeightUsed()) {
        desc.pName = "dof_blur_mipmap_weight";
        desc.format = kFormatDefault;
        AllocTexture(holder, &param.blurWeight, desc);
    }

    if (context.IsDepthBlurUsed()) {
        const u32 levels = static_cast<u32>(std::ceil(context.depthBlurAdd.ref()));
        desc.pName = "dof_depth_mipmap";
        desc.format = kFormatDefault;
        desc.width = width / 2;
        desc.height = height / 2;
        desc.mipLevels = context.IsBlurWeightUsed() && levels + 1 < 3 ? levels + 2 : levels + 1;
        AllocTexture(holder, &param.depthMipmap, desc);
    }
}

void DofStage::SetTexelUniform(agl::JobHolder& holder, const agl::ShaderProgram& program, const ShadowTextureSampler& sampler,
                               u32 level) const {
    const f32 values[4] = {0.5f / GetLevelWidth(sampler, level) * texelScale, 0.5f / GetLevelHeight(sampler, level) * texelScale,
                           0.0f, 0.0f};
    program.SetUniformVec4(holder, kSlotTexel, values);
}

void DofStage::DrawDepthMipmap(agl::JobHolder& holder, DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    if (!context.IsDepthBlurUsed()) return;
    DofViewParam& param = *draw.pParam;
    ShadowTextureSampler& depth = param.depthMipmap.sampler;
    draw.pass = DofDraw::Pass_DepthMipmap;
    agl::DrawState state;
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask = (state.colorMask & ~0xfu) | 1;
    state.Apply(holder);

    // The first level: how near each depth is
    SetTarget(&param, depth);
    depth.SetFilter(kLinear, kLinear, kLinear);
    const agl::ShaderProgram* pProgram = agl::GetSystemShaderProgram(kProgramDepth)->pVariations->GetVariation(draw.flagA);
    pProgram->Activate(holder);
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
    pProgram->Activate(holder);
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

void DofStage::DrawFullMipmap(agl::JobHolder& holder, DofViewParam& param) {
    agl::Viewport viewport;
    param.buffer.SetMipLevel(0);
    viewport.bounds = agl::CalcViewportBounds(param.buffer.GetVirtualWidth(), param.buffer.GetVirtualHeight(), agl::GetViewportMode());
    param.buffer.Begin(holder, 1);
    agl::ApplyViewportScissor(viewport, holder, param.buffer);
    param.color.SetFilter(kLinear, kLinear, kPoint);
    DrawTexture(holder, param.color, TextureDrawArg{});
    param.buffer.End(holder);
    ShadowTextureBarrier(param.target.GetTexture(), &holder, nvn::BarrierBits_OrderFragments);
}

void DofStage::BindFirstMipmap(agl::JobHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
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
    program.SetUniformVec4(holder, kSlotDepthRange, range);
    const f32 width = GetLevelWidth(param.color, 0);
    const f32 height = GetLevelHeight(param.color, 0);
    const f32 size[4] = {1.0f / width, 1.0f / height, width, height};
    program.SetUniformVec4(holder, kSlotTexel, size);
    if (context.enableVignettingBlur.ref() == 1) SetVignettingUniform(holder, draw, program);
}

void DofStage::DrawBlurMipmap(agl::JobHolder& holder, DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    DofViewParam& param = *draw.pParam;
    ShadowTextureSampler& blur = param.blurMipmap.sampler;
    ShadowTextureSampler& weight = param.blurWeight.sampler;
    const bool isFull = context.IsIndirectFromFull();
    const bool useWeight = context.IsBlurWeightUsed();
    draw.pass = DofDraw::Pass_Mipmap;
    agl::DrawState state;
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    state.colorMask = (state.colorMask & ~0xfu) | 7 | static_cast<u32>(this->context.enableReduceDraw.ref()) << 3;
    state.Apply(holder);

    SetTarget(&param, blur);
    agl::RenderTargetColor weightTarget;
    const agl::ShaderProgram* pProgram = context.pMipmapProgram;
    pProgram->Activate(holder);
    blur.SetFilter(kLinear, kLinear, kLinear);
    weight.SetFilter(kLinear, kLinear, kLinear);
    const u32 levelCount = blur.view.info.mipCount;
    for (u32 level = 0; level < levelCount; ++level) {
        if (level == 0 && isFull) {
            DrawFullMipmap(holder, param);
            pProgram->Activate(holder);
            continue;
        }
        if (level == 0) {
            if (useWeight) {
                weightTarget.ApplyTextureData(param.blurWeight.pTexture, 0, 0);
                param.buffer.SetRenderTargetColor(1, &weightTarget);
                draw.pass = DofDraw::Pass_FirstMipmap;
                pProgram = context.pFirstMipmapPrograms[draw.flagA];
                pProgram->Activate(holder);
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
                pProgram->Activate(holder);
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
                pProgram->SetUniformVec4(holder, kSlotTexel, values);
            } else {
                SetTexelUniform(holder, *pProgram, blur, level);
            }
        }
        SetDepthModeUniform(holder, *pProgram);
        if (useWeight) weightTarget.SetMipLevel(level);
        param.buffer.SetMipLevel(level);
        BeginBuffer(holder, param.buffer);
        DrawMesh(holder, draw);
        EndBuffer(holder, param.buffer);
    }

    blur.SetFilter(kLinear, kLinear, ShadowSamplerFilter::MipLinear);
    blur.SetLod(0.0f, static_cast<f32>(levelCount) - 1.0f, 0.0f);
    // (what the engine's target releases when it goes)
    if (weightTarget.HasTexture()) GetTextureViewManager().ReleaseView(weightTarget.GetTextureId());
}

void DofStage::BeginReducedDraw(agl::JobHolder& holder, const DofDraw& draw, const agl::DrawState& finalState) {
    DofViewParam& param = *draw.pParam;
    ShadowTextureSampler& blur = param.blurMipmap.sampler;
    param.buffer.SetRenderTargetColor(0, &param.target);
    param.target.ApplyTextureData(reinterpret_cast<const agl::TextureData*>(&blur), 0, 0);
    // A blur as large as the target: its second level
    const bool isTargetSize = static_cast<f32>(draw.width) == GetLevelWidth(blur, 0) && static_cast<f32>(draw.height) == GetLevelHeight(blur, 0);
    const u32 level = isTargetSize ? 1 : 0;
    param.final.ApplyTextureData(reinterpret_cast<const ShadowViewSource&>(blur));
    param.final.SetFilter(kLinear, kLinear, kLinear);
    param.final.SetLod(static_cast<f32>(level), static_cast<f32>(level), 0.0f);
    param.buffer.SetMipLevel(level);
    BeginBuffer(holder, param.buffer);
    agl::DrawState state = finalState;
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask |= 0xf;
    state.Apply(holder);
}

void DofStage::EndReducedDraw(agl::JobHolder& holder, const DofDraw& draw, const agl::DrawState& finalState) {
    DofDraw upsample = draw;
    upsample.pass = DofDraw::Pass_Upsample;
    finalState.ApplyDepth(holder);
    finalState.ApplyBlend(holder);
    finalState.ApplyColorMask(holder);
    draw.pParam->buffer.End(holder);
    ShadowTextureBarrier(draw.pParam->target.GetTexture(), &holder, nvn::BarrierBits_OrderFragments);
    BeginBuffer(holder, *draw.pBuffer);
    const agl::ShaderProgram& program = *draw.pContext->pUpsampleProgram;
    program.Activate(holder);
    SetUpsampleUniform(holder, upsample, program);
    DrawMesh(holder, upsample);
}

const agl::ShaderProgram& DofStage::GetFinalProgram(const DofDraw& draw) const {
    const DofContext& drawContext = *draw.pContext;
    if (finalType == FinalType_1) return *drawContext.pFinalPrograms1[draw.flagA];
    return *(context.IsIndirectUsed() ? drawContext.pFinalIndirectPrograms : drawContext.pFinalPrograms)[draw.flagA];
}

void DofStage::BindIndirect(agl::JobHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    DofContext& drawContext = *draw.pContext;
    const f32 pixelWidth = 1.0f / static_cast<f32>(draw.width);
    BindSampler(holder, program, kTextureIndirect, indirectTexture);
    drawContext.indirectUniform.x = pixelWidth;
    drawContext.indirectUniform.y = 1.0f / static_cast<f32>(draw.height);
    drawContext.indirectUniform.z = 1.0f / (pixelWidth * static_cast<f32>(draw.height));
    drawContext.indirectUniform.w = drawContext.indirectScale.ref();
    program.SetUniformVec4(holder, kSlotIndirect, &drawContext.indirectUniform.x);
    program.SetUniformVec4(holder, kSlotUnk570, drawContext.unk570);
}

void DofStage::BindFinal(agl::JobHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    const DofContext& drawContext = *draw.pContext;
    DofViewParam& param = *draw.pParam;
    const f32 level = drawContext.level.ref();
    f32 farMax = drawContext.dofFarMax.ref();
    if (draw.flagA == 1) farMax = (farMax - draw.nearZ) / (draw.farZ - draw.nearZ);
    const f32 levels[4] = {level, std::exp2(level), farMax, 1.0f - drawContext.saturateMin.ref()};
    program.SetUniformVec4(holder, kSlotLevel, levels);

    const f32 pixelWidth = 1.0f / static_cast<f32>(draw.width);
    const f32 pixelHeight = 1.0f / static_cast<f32>(draw.height);
    const f32 x = std::cos(sampleAngle * kDegreeToRadian) * sampleRadius;
    const f32 y = std::sin(sampleAngle * kDegreeToRadian) * sampleRadius;
    const f32 offsets[4] = {pixelWidth * x, pixelHeight * y, -(y * pixelWidth), pixelHeight * x};
    program.SetUniformVec4(holder, kSlotTexel, offsets);
    SetFinalRangeUniform(holder, program, draw);
    SetDepthModeUniform(holder, program);
    SetWeightUniforms(holder, program, draw);
    program.SetUniformVec4(holder, kSlotFarMulColor, &drawContext.farMulColor.ref().x);

    BindSampler(holder, program, kTextureBlur, param.blurMipmap.sampler);
    if (drawContext.IsDepthBlurUsed()) BindSampler(holder, program, kTextureDepthMipmap, param.depthMipmap.sampler);
    BindSampler(holder, program, kTextureDepth, param.texture);
    if (drawContext.IsIndirectUsed()) BindIndirect(holder, program, draw);
    if (drawContext.IsIndirectUsed() || context.unk584 != 0) {
        const f32 values[4] = {drawContext.unk560[0], drawContext.unk560[1], drawContext.unk560[2], unk8d8};
        program.SetUniformVec4(holder, kSlotUnk560, values);
    }
    if (drawContext.enableVignettingBlur.ref() == 1) SetVignettingUniform(holder, draw, program);
}

void DofStage::DrawBlur(agl::JobHolder& holder, DofDraw& draw) {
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
        state.Apply(holder);
    }
    const agl::ShaderProgram& program = GetFinalProgram(draw);
    program.Activate(holder);
    BindFinal(holder, program, draw);
    DrawMesh(holder, draw);
    if (isReduced) EndReducedDraw(holder, draw, state);
    draw.pBuffer->End(holder);
}

void DofStage::DrawVignetting(agl::JobHolder& holder, DofDraw& draw) {
    const DofContext& drawContext = *draw.pContext;
    const s32 blend = drawContext.vignettingBlend.ref();
    // (the final picture has drawn it)
    if (drawContext.enableVignettingBlur.ref() == 1 && drawContext.enableVignetting2Shape.ref() != 1 && blend == 0 &&
        drawContext.level.ref() > 0.0f) {
        return;
    }
    draw.pass = DofDraw::Pass_Vignetting;
    agl::DrawState state;
    state.depthTest = 0;
    state.depthWrite = 0;
    SetColorMask(&state, kColorMaskRgb);
    SetVignettingBlend(&state, blend);
    state.Apply(holder);
    BeginBuffer(holder, *draw.pBuffer);
    const agl::ShaderProgram& program = *drawContext.pVignettingProgram;
    program.Activate(holder);
    SetVignettingUniform(holder, draw, program);
    DrawMesh(holder, draw);
    draw.pBuffer->End(holder);
}

void DofStage::FreeFinalTextures(u32 view) {
    DofViewParam& param = pViewParams[view < viewParamCount ? view : 0];
    FreeTexture(&param.blurMipmap);
    FreeTexture(&param.blurWeight);
    FreeTexture(&param.depthMipmap);
}

void DofStage::DrawFinal(agl::JobHolder& holder, DofDraw& draw) {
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
