// The depth of field's first version: its temporary textures and the order of its passes.
#include <algorithm>
#include <cmath>

#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RenderTarget.h"
#include "gsys/gsys_PostStage.h"

namespace gsys {

namespace {

constexpr u32 kFormatDefault = 1;
constexpr u32 kFormatColor = 0x1a;
constexpr u32 kFormatColorOwnTarget = 0x23;   // what a kFormatColor target's blur takes with the stage's own target

u32 Max1(u32 size) {
    return size > 1 ? size : 1;
}

u32 GetLevelHeight(const agl::RenderTarget& target) {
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
    const u32 height = GetLevelHeight(color);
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
