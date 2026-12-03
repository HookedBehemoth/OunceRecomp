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

}  // namespace gsys
