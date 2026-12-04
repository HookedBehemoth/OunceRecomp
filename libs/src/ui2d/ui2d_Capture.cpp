#include "ui2d/ui2d_Capture.h"

#include <cmath>

#include "agl/agl_GameLayer.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_PostStage.h"
#include "nvn/nvn_Procs.h"

namespace ui2d {

namespace {

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

/// A texture that agl has drawn on from the target (a blur of what is behind), and draws into a capture
struct AglCapture {
    u8 reserved000[0x5e0] = {};
    void* pResult = nullptr;   // +0x5e0: a dynamic texture; null: the texture itself
};
static_assert(NN_OFFSETOF(AglCapture, pResult) == 0x5e0);

constexpr u32 kCopy_FlipY = 1u << 3;
constexpr u32 kClearMask_Alpha = 1u << 3;

}  // namespace

void CaptureTexture::Free() {
    if (isAllocated == 0) return;
    if (hasOwnTexture != 1) {
        void* pTexture = pDynamicTexture;
        agl::record::FreeTexture(pTexture);
        slot = nn::gfx::DescriptorSlot(~0ull);
        pDynamicTexture = nullptr;
    }
    isAllocated = 0;
    frame = 0xff;
}

void CaptureTexture::Clear(DrawState& state, Framebuffer& framebuffer, const f32 color[4]) const {
    state.EndTarget();
    if (hasOwnTexture == 1) {
        ClearView(state.GetNvn(), colorView, color);
    } else {
        framebuffer.ClearTexture(*pDynamicTexture, color);
    }
}

void CaptureTexture::SetTarget(DrawState& state, Framebuffer& framebuffer) const {
    if (hasOwnTexture == 1) {
        state.SetTarget(&colorView);
    } else {
        state.SetTarget(framebuffer, *pDynamicTexture);
    }
    state.SetViewport(viewport);
    state.SetScissor(scissor);
}

void CaptureTexture::ClearAndSetTarget(DrawState& state, Framebuffer& framebuffer, const f32 color[4]) const {
    Clear(state, framebuffer, color);
    SetTarget(state, framebuffer);
}

void CaptureTexture::CopyFrom(DrawState& state, const RenderTargetInfo& target, const Rect& rect, bool isYDown) const {
    const f32 targetWidth = static_cast<f32>(target.width);
    const f32 targetHeight = static_cast<f32>(target.height);
    const f32 right = rect.x + rect.width;
    const f32 lower = rect.y + rect.height;
    if (!(rect.x < targetWidth && right > 0.0f && rect.y < targetHeight && lower > 0.0f)) return;

    // What of it the target has, and where that is in the texture
    const f32 scaleX = static_cast<f32>(width) / rect.width;
    const f32 scaleY = static_cast<f32>(height) / rect.height;
    const f32 left = rect.x < 0.0f ? 0.0f : rect.x;
    const f32 sizeX = (right > targetWidth ? targetWidth : right) - left;
    const f32 fromBottom = targetHeight - lower;
    f32 top;
    f32 end;
    f32 cut;
    if (isYDown) {
        top = rect.y < 0.0f ? 0.0f : rect.y;
        end = lower;
        cut = lower - targetHeight;
    } else {
        top = fromBottom < 0.0f ? 0.0f : fromBottom;
        end = rect.height + fromBottom;
        cut = fromBottom > -0.0f ? 0.0f : -fromBottom;
    }
    const f32 sizeY = (end > targetHeight ? targetHeight : end) - top;
    CopyRegion from = CopyRegion::FromRect({left, top, sizeX, sizeY});
    const CopyRegion to = CopyRegion::FromRect(
        {std::fmax(-rect.x, 0.0f) * scaleX, std::fmax(cut * scaleY, 0.0f), sizeX * scaleX, scaleY * sizeY});
    const Rect& area = target.area;
    if (area.width != 0.0f || area.height != 0.0f) {
        const f32 areaScaleX = area.width / targetWidth;
        const f32 areaScaleY = area.height / targetHeight;
        const s32 row = target.height - (from.y + from.height);
        from.x = static_cast<s32>(std::fma(static_cast<f32>(from.x), areaScaleX, area.x));
        from.y = static_cast<s32>(std::fma(static_cast<f32>(row), areaScaleY, area.y));
        from.width = static_cast<s32>(areaScaleX * static_cast<f32>(from.width));
        from.height = static_cast<s32>(areaScaleY * static_cast<f32>(from.height));
    }
    const void* pTo = texture.texture.GetNvnTexture();
    if (!isYDown) {
        state.EndTarget();
        CopyTexture(state.GetNvn(), pTo, to, target.pNvnTexture, from);
        return;
    }
    // Upside down, and with an alpha of 1
    struct {
        u8 data[0x10] = {};
    } fromView, toView;
    const s32 fromRegion[6] = {from.x, from.y, 0, from.width, from.height, 1};
    const s32 toRegion[6] = {to.x, to.y, 0, to.width, to.height, 1};
    Nvn().TextureViewSetDefaults(&fromView);
    Nvn().TextureViewSetLevels(&fromView, 0, 1);
    Nvn().TextureViewSetDefaults(&toView);
    Nvn().TextureViewSetLevels(&toView, 0, 1);
    Nvn().CommandBufferCopyTextureToTexture(state.GetNvn(), target.pNvnTexture, &fromView, fromRegion, pTo, &toView, toRegion, kCopy_FlipY);
    static constexpr f32 Opaque[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    Nvn().CommandBufferClearTexture(state.GetNvn(), pTo, &toView, toRegion, Opaque, kClearMask_Alpha);
}

void CopyCapture(DrawState& state, const CaptureTexture& to, const CaptureTexture& from) {
    CopyRegion toRegion;
    toRegion.width = to.width;
    toRegion.height = to.height;
    CopyRegion fromRegion;
    fromRegion.width = from.width;
    fromRegion.height = from.height;
    state.EndTarget();
    CopyTexture(state.GetNvn(), to.texture.texture.GetNvnTexture(), toRegion, from.texture.texture.GetNvnTexture(), fromRegion);
}

void CapturePicture::Filter(DrawState& state, agl::DrawHolder& holder, agl::RenderBuffer& buffer, const Pane& pane) {
    state.EndTarget();
    if (drawn.hasOwnTexture == 1) {
        CopyCapture(state, *pFiltered, drawn);
        state.MakeReadable();
        return;
    }
    // The filters of agl's capture, then their result into the second texture
    auto* pCapture = static_cast<AglCapture*>(pane.pCapture);
    if (pane.GetKind() != PaneKind::Capture || pCapture == nullptr) return;
    const bool hasTarget = (holder.savedFlags & (agl::DrawHolder::SavedFlag_Label | agl::DrawHolder::SavedFlag_State)) != 0;
    if (hasTarget) agl::record::PopTarget(holder);
    constexpr u32 kFragments = 1u << 1;
    agl::record::BarrierTarget barrier;
    barrier.pPool = this;   // (there is something to wait for)
    agl::record::Barrier(holder, barrier, {kFragments});
    agl::BeginLayerCapture(pCapture, holder, drawn.pDynamicTexture);
    agl::DrawState drawState;
    agl::record::Initialize(drawState);
    drawState.depthTest = 0;
    drawState.flags &= ~1u;
    agl::record::Apply(holder, drawState);

    agl::record::LocalColorTarget target;
    target.SetTexture(pFiltered->pDynamicTexture);
    agl::record::LocalBuffer local;
    local.SetSize({static_cast<f32>(pFiltered->pDynamicTexture->GetWidth()), static_cast<f32>(pFiltered->pDynamicTexture->GetHeight())});
    local.buffer.SetRenderTargetColor(0, &target.Get());
    agl::record::SetViewport(holder, local.viewport, local.buffer);
    agl::record::Sampler shown(true);
    shown.Set(pCapture->pResult != nullptr ? pCapture->pResult : drawn.pDynamicTexture);
    agl::record::BeginTargets(holder, local.buffer, 0);
    gsys::DrawFullTexture(holder, reinterpret_cast<gsys::ShadowTextureSampler&>(shown.Get()), {});
    agl::record::PopTarget(holder);
    agl::record::FreeTexture(pCapture->pResult);
    if ((holder.savedFlags & (agl::DrawHolder::SavedFlag_Label | agl::DrawHolder::SavedFlag_State)) != 0) {
        agl::record::PopTarget(holder);
    }
}

void CapturePicture::FreeTextures() {
    if (drawn.frame == CaptureTexture::Frame_Every && drawn.isAllocated != 0) drawn.Free();
    if (HasFilter() && pFiltered->frame == CaptureTexture::Frame_Every && pFiltered->isAllocated != 0) pFiltered->Free();
}

}  // namespace ui2d
