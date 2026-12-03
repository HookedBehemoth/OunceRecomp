#include "agl/agl_WindowBlit.h"

#include <algorithm>

#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Procs.h"

namespace agl {

namespace {

constexpr u32 kFormatRgba8Srgb = 0x38;   // NVN's
constexpr u16 kTextureArray = 3;
constexpr usize kVtableHeader = 0x10;

struct DebugArguments {
    u8 kind = 0;
    u8 isConverted = 0;
    u8 isPlain = 0;
    u8 reserved03 = 0;
    u16 unk04 = 0x50;
};

/// An NVNtextureView
struct TextureView {
    u8 storage[0x80] = {};
};

constexpr usize kTextureData = 0x8;   // (a target's texture data is behind its functions)

void* GetTextureData(RenderTargetColor& source) { return reinterpret_cast<u8*>(&source) + kTextureData; }

bool HasMemory(RenderTargetColor& source) {
    return static_cast<const record::BarrierTarget*>(GetTextureData(source))->pPool != nullptr;
}

void WaitForSource(void* pCmd) {
    constexpr u32 kTargetBarrier = 0x12;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (GetRenderManager().barrierFlags & RenderManager::BarrierFlag_L2Cache) != 0;
    nvn::GetProcs().CommandBufferBarrier(pCmd, takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

void SetState(DrawHolder& holder) {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    record::Apply(holder, state);
}

/// The whole source, on the window's rectangle
Viewport MakeViewport(f32 width, f32 height) {
    const engine::Addresses& addresses = engine::GetAddresses();
    Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(addresses.pViewportVtable) + kVtableHeader;
    viewport.bounds.mode = *static_cast<const u32*>(addresses.pViewportMode);
    const bool isTurned = viewport.bounds.mode == 1 || viewport.bounds.mode == 2;
    if (isTurned) std::swap(width, height);
    viewport.bounds.x0 = 0.0f;
    viewport.bounds.y0 = 0.0f;
    viewport.bounds.x1 = width;
    viewport.bounds.y1 = height;
    viewport.bounds.depthNear = 0.0f;
    viewport.bounds.depthFar = 1.0f;
    return viewport;
}

void SetTarget(void* pCmd, const BlitWindow& window, bool isSrgb) {
    const nvn::Procs& nvn = nvn::GetProcs();
    if (!isSrgb) {
        nvn.CommandBufferSetRenderTargets(pCmd, 1, window.GetTexture(), nullptr, nullptr, nullptr);
        return;
    }
    TextureView view;
    nvn.TextureViewSetDefaults(&view);
    nvn.TextureViewSetFormat(&view, kFormatRgba8Srgb);
    const void* pView = &view;
    nvn.CommandBufferSetRenderTargets(pCmd, 1, window.GetTexture(), &pView, nullptr, nullptr);
}

}  // namespace

void WindowBlit::DrawRgba8(DrawHolder& target, BlitWindow& window) const {
    const engine::Calls& calls = engine::GetCalls();
    const engine::Addresses& addresses = engine::GetAddresses();
    window.isDrawn = 1;
    DrawHolder holder;
    holder.pCommands = target.pCommands;
    holder.pList = nullptr;
    if (HasMemory(*pSource)) WaitForSource(holder.pCommands);
    SetState(holder);

    const f32 width = static_cast<f32>(std::max<u32>(pSource->GetWidth(), 1));
    const bool keepsHeight = pSource->GetImageDimension() == kTextureArray;
    const f32 height = static_cast<f32>(keepsHeight ? pSource->GetHeight() : std::max<u32>(pSource->GetHeight(), 1));
    const f32 area[4] = {static_cast<f32>(window.x0), static_cast<f32>(window.y0), static_cast<f32>(window.x1),
                         static_cast<f32>(window.y1)};
    Viewport viewport = MakeViewport(width, height);
    RenderBuffer buffer;
    buffer.SetVirtualSize(width, height);
    buffer.SetPhysicalArea(std::min(area[0], area[2]), std::min(area[1], area[3]), std::max(area[0], area[2]),
                           std::max(area[1], area[3]));
    record::SetViewport(holder, viewport, buffer);

    record::Sampler sampler(false);
    sampler.Set(GetTextureData(*pSource));
    SetTarget(holder.pCommands, window, (mode & Mode_Mask) == Mode_SrgbView);
    holder.labels[0] = addresses.pEmptyString;
    holder.savedFlags |= DrawHolder::SavedFlag_State;
    holder.stateFlags |= DrawHolder::StateFlag_Saved;

    record::TextureDraw draw;
    draw.pSampler = reinterpret_cast<TextureSamplerData*>(&sampler.Get());
    draw.pViewport = &viewport;
    draw.pScale = static_cast<const f32*>(addresses.pBlitUnkA);      // 1, 1
    draw.pPosition = static_cast<const f32*>(addresses.pBlitUnkB);   // 0, 0
    draw.isOtherVariation = isFlipped == 1 ? 1 : 0;
    draw.unk24 = window.x1;
    draw.unk28 = window.y1;
    const bool isConverted = (mode & Mode_Mask) == Mode_Convert;
    if (debugKind != 0) {
        DebugArguments debug;
        debug.kind = debugKind;
        debug.isPlain = isConverted ? 0 : 1;
        calls.blit_debug(&holder, &debug);
    } else if (isConverted) {
        calls.blit_convert(&holder, draw.pSampler, &viewport, const_cast<f32*>(draw.pScale), const_cast<f32*>(draw.pPosition),
                           &draw.isOtherVariation);
    } else {
        record::CopyTexture(holder, draw);
    }
    holder.savedFlags &= static_cast<u8>(~DrawHolder::SavedFlag_State);
    holder.stateFlags &= static_cast<u8>(~DrawHolder::StateFlag_Saved);
    if ((holder.savedFlags & DrawHolder::SavedFlag_Label) != 0) holder.stateFlags |= DrawHolder::StateFlag_Saved;
    void* pOverlay = *static_cast<void* const*>(addresses.pBlitOverlay);
    if (pOverlay != nullptr) calls.blit_overlay(pOverlay, &holder, &window);
}

}  // namespace agl
