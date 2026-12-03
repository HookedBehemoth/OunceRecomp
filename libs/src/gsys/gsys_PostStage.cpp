// The gates of a view's depth of field and bloom.
#include "gsys/gsys_PostStage.h"


namespace gsys {

namespace {

constexpr u32 kGraphicsFlag_L2Barrier = 1u << 1;
constexpr u32 kDepthBarrier = nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture;

/// Entry `index`, or the first when it is past the count
u32 ClampIndex(u32 index, u32 count) {
    return index < count ? index : 0;
}

bool IsViewOn(u32 viewMask, u32 view) {
    return (viewMask >> (view & 31) & 1) != 0;
}

}  // namespace

void DofStage::Draw(agl::JobHolder& holder, u32 view, const agl::RenderBuffer& buffer, const ShadowViewSource* pTexture, u32 unkFlagA,
                    u32 unkFlagB, u32 unkFlagC, f32 nearZ, f32 farZ) {
    if (enabled != 1 || !IsViewOn(viewMask, view)) return;
    if (GetTargetTexture(*buffer.GetRenderTargetColor(0)).depthView.word10 != 0) {
        const bool l2 = (GetGraphicsSystemFlags() & kGraphicsFlag_L2Barrier) != 0;
        holder.commandBuffer.Barrier(l2 ? kDepthBarrier | nvn::BarrierBits_InvalidateL2Cache : kDepthBarrier);
    }
    if (type == Type_Final) {
        DofDraw draw;
        InitDraw(&draw, view, pViewParams[ClampIndex(view, viewParamCount)],
                 ppContexts[ClampIndex(contextMask & view, contextCount)], buffer, *pTexture, (unkFlagA & 1) != 0,
                 (unkFlagB & 1) != 0, (unkFlagC & 1) != 0, nearZ, farZ);
        DrawFinal(reinterpret_cast<agl::DrawHolder&>(holder), draw);
    } else if (type == Type_Other) {
        other.Draw(holder, view, buffer, (unkFlagC & 1) != 0, nearZ, farZ);
    }
}

const void* BloomStage::GetLightShaftTarget(u32 view) const {
    if (pLightShaft == nullptr || pOptions->enableLightShaft != 1) return nullptr;
    const u32 shaftContext = ClampIndex(pLightShaft->contextMask & view, pLightShaft->contextCount);
    if (pLightShaft->ppContexts[shaftContext]->enabled != 1) return nullptr;
    const u32 bloomContext = ClampIndex(pBloom->contextMask & view, pBloom->contextCount);
    if (pBloom->ppContexts[bloomContext]->useLightShaft != 1) return nullptr;
    return pLightShaft->pViews[ClampIndex(view, pLightShaft->viewCount)].GetCurrentTarget();
}

bool BloomStage::IsDetectUsed() const {
    const bool allowed = pOptions->enableBloomDetect == 1 && pDetect != nullptr && (flags & Flag_NoDetect) == 0;
    return (allowed && (detectReady & 1) != 0) || (flags & Flag_ForceDetect) != 0;
}

void BloomStage::Draw(agl::JobHolder& holder, const BloomView& view, const PostTexture* pTexture) {
    if (pOptions->enableBloom != 1 || pBloom == nullptr || pBloom->enabled != 1) return;
    if (!IsViewOn(pBloom->viewMask, view.index)) return;

    BloomDrawArg arg;
    arg.pBuffer = view.pBuffer;
    arg.pViewport = view.pViewport;
    arg.pTexture = pTexture;
    arg.isOtherFormat = pTexture != nullptr && !(pTexture->format >= 0x5a && pTexture->format <= 0x5e);
    arg.pBufferInfo = view.pBuffer->GetRenderTargetColor(0)->GetTexture();
    arg.pLightShaft = GetLightShaftTarget(view.index);
    pBloom->DrawPass(reinterpret_cast<agl::DrawHolder&>(holder), view.index, arg, IsDetectUsed() ? 1 : 0);
}

}  // namespace gsys
