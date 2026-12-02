// The depth of field's first version: its temporary textures and the order of its passes.
#include <algorithm>
#include <cmath>

#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "gsys/gsys_PostPass.h"
#include "gsys/gsys_PostStage.h"

namespace gsys {

namespace {

constexpr s32 kProgramDepth = 77;
constexpr u32 kSlotDepthRange = 6;
constexpr u32 kSlotDepthMode = 7;
constexpr u32 kSlotTexel = 8;
constexpr u32 kTextureColor = 0;
constexpr u32 kTextureDepth = 1;
constexpr u32 kTextureDepthMipmap = 3;
constexpr f32 kMinDepthRange = 0.1f;
constexpr u8 kPoint = ShadowSamplerFilter::None;
constexpr u8 kLinear = ShadowSamplerFilter::Value1;
constexpr u32 kGraphicsFlag_L2Barrier = 1u << 1;
constexpr u32 kTextureBarrier = nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture;
constexpr u32 kFormatDefault = 1;
constexpr u32 kFormatColor = 0x1a;
constexpr u32 kFormatColorOwnTarget = 0x23;   // what a kFormatColor target's blur takes with the stage's own target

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

/// The near blur's range of depths: none of it at the far end, all of it at the near end
void SetNearRangeUniform(agl::JobHolder& holder, const agl::ShaderProgram& program, const DofDraw& draw) {
    const DofContext& context = *draw.pContext;
    const f32 range = draw.farZ - draw.nearZ;
    const f32 first = std::min(context.farStart.ref(), context.farEnd.ref());
    f32 last = std::max(context.farStart.ref(), context.farEnd.ref());
    if (last - first < kMinDepthRange) last += kMinDepthRange;
    const bool isLinear = draw.flagA == 1;
    const f32 scale = (isLinear ? range : 1.0f) / (first - last);
    const f32 offset = -((isLinear ? (last - draw.nearZ) / range : last) * scale);
    const f32 values[4] = {1.0f / draw.nearZ, (1.0f - draw.nearZ / draw.farZ) / draw.nearZ, scale, offset};
    program.SetUniformVec4(holder, kSlotDepthRange, values);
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
    desc.format = useOwnTarget == 1 && color.GetFormat() == kFormatColor ? kFormatColorOwnTarget : color.GetFormat();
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
    state.colorMask = (state.colorMask & ~0xfu) | 7 | static_cast<u32>(useOwnTarget) << 3;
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
