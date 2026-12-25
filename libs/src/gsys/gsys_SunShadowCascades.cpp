#include "gsys/gsys_SunShadow.h"

namespace gsys {

namespace {

constexpr u32 kFinishVarianceShadowMap = 1;   // SunShadowTarget::finishMode
constexpr u32 kBarrierBits = 0x12;
constexpr u32 kBarrierBitsExtended = 0x112;   // with GetGraphicsSystemFlags() bit 1

}  // namespace

void SunShadow::DrawCascades(agl::JobHolder* pHolder) {
    ShadowCascadeArg arg;
    arg.pShadow = this;
    arg.pHolder = pHolder;
    if (static_cast<s32>(recordCount) >= 1) {
        const u32 cascades = static_cast<u32>(cascadeCount > 1 ? cascadeCount : 1);
        const u32 count = cascades < recordCount ? cascades : recordCount;
        for (u32 k = 0; k < count; k++) {
            const ShadowCascadeRecord& record = GetRecord(static_cast<s32>(k));
            target.BeginCascade(pHolder, static_cast<s32>(k), record.fitOffset, record.fitScale, 1);
            arg.cascade = static_cast<s32>(k);
            if (pCascadeCallback != nullptr) pCascadeCallback->Invoke(&arg);
            target.EndCascade(pHolder, static_cast<s32>(k));
        }
    }
    if (target.finishMode == kFinishVarianceShadowMap) target.DrawVarianceShadowMap(pHolder);
}

void SunShadowTarget::EndCascade(agl::JobHolder* pHolder, s32 cascade) {
    // The holder's target stack: one level dropped, the state reset, then the target on top popped
    if (pHolder->targetDepth > 0) pHolder->targetDepth--;
    const agl::HolderSavedFlag savedFlags = pHolder->savedFlags;
    pHolder->boundState = nullptr;
    pHolder->savedFlags = savedFlags & ~agl::HolderSavedFlag::Label;
    const u8 stateFlags = pHolder->commandBuffer.GetStateFlags();
    pHolder->commandBuffer.SetStateFlags(static_cast<u8>((stateFlags & ~2u) | nn::util::ToUnderlying(savedFlags & agl::HolderSavedFlag::State)));
    if (pHolder->targetDepth > 0) {
        pHolder->targetDepth--;
        agl::RenderTarget* pTop = pHolder->ppTargets[pHolder->targetDepth];
        if (pTop != nullptr) PopShadowRenderTarget(pTop, pHolder);
    }

    if (depthTarget.texture.memory.pPool != nullptr) {
        const u32 bits = (GetGraphicsSystemFlags() & 2) != 0 ? kBarrierBitsExtended : kBarrierBits;
        ShadowBarrier(pHolder, bits);
    }
    if (cascade == static_cast<s32>(layerCount) - 1) pSampledView = &depthView;
}

}  // namespace gsys
