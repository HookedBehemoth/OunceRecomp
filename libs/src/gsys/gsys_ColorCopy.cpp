#include "gsys/gsys_ColorCopy.h"

#include <cstring>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ViewCameraHolder.h"

namespace gsys {

namespace {

constexpr u32 kRenderBufferEnd = 0x28 / 8;
constexpr u32 kCaptureRunning = 0xfu << 6;
constexpr u32 kDebugCapture = 3u << 15;
constexpr u32 kDebugOverride = 1u << 5;   // the switches are the debug word's bits

/// What the result's textures are drawn with
struct ResultInput {
    const void* pLinearDepth = nullptr;   // a texture sampler
    const agl::UniformBlock* pViewBlock = nullptr;
    nn::util::MatrixRowMajor4x3f viewMatrix{};
};
static_assert(sizeof(ResultInput) == 0x40);

/// The table of the cameras' layers (its first part)
struct CameraLayers {
    static constexpr u8 Flag_Draw = 1u << 1;

    u8 reserved000[0x1d4] = {};
    u8 flags = 0;   // +0x1d4
};
static_assert(NN_OFFSETOF(CameraLayers, flags) == 0x1d4);

bool AreLayersDrawn() {
    const auto& layers = **static_cast<const CameraLayers* const*>(engine::GetAddresses().pCameraLayers);
    return (layers.flags & CameraLayers::Flag_Draw) != 0;
}

void BeginView(const ColorCopyEvent& event) {
    agl::record::BeginView(*event.pHolder, reinterpret_cast<const agl::record::ViewTargets&>(*event.pView));
}

void EndView(const ColorCopyEvent& event) {
    auto* pTarget = const_cast<RmViewViewport*>(event.pView->pViewport);
    if (pTarget == nullptr) return;
    void* pCode = engine::GetVirtual(pTarget, kRenderBufferEnd);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        agl::record::PopTarget(*event.pHolder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, pTarget, event.pHolder);
    }
}

void SetTestState(agl::DrawHolder& holder) {
    constexpr u32 kBlendTargets = 0xf;
    constexpr u8 kDepthFunc = 5;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    state.flags = kBlendTargets;
    agl::record::Apply(holder, state);
    state.depthFunc = kDepthFunc;
    agl::record::Apply(holder, state);
}

}  // namespace

bool ColorCopyPass::IsCapturing() const {
    return (captureFlags & kCaptureRunning) != 0 || (debugFlags & kDebugCapture) != 0;
}

bool ColorCopyPass::GetSwitch(u32 switchBit, u32 debugBit) const {
    if ((debugFlags & kDebugOverride) != 0) return (debugFlags >> debugBit & 1) != 0;
    return (switches >> switchBit & 1) != 0;
}

void ColorCopyPass::CopyTarget(void* pCopyPart, const ColorCopyEvent& event, u32 viewSlot) {
    RenderPassConfigEntry& entry = event.pPipeline->pPassConfig->GetEntry(viewSlot);
    engine::GetCalls().color_copy_draw(pCopyPart, event.pHolder, 0, entry.preToneTarget, &entry.preToneViewport);
}

void ColorCopyPass::DrawView(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    calls.color_copy_first_draw(pFirst, &holder, &view);
    BeginView(event);
    if ((pState->flags & 1) != 0) SetTestState(holder);
    if (AreLayersDrawn()) calls.color_copy_layers_draw(pLayerDraw, &holder, &view);
    if ((pCameraAlpha->flags & 1) != 0) {
        calls.camera_alpha_depth_draw(pCameraAlpha, &holder, viewSlot, 1);
        calls.camera_alpha_colour_draw(pCameraAlpha, &holder, viewSlot, nullptr, 1);
    }
    calls.color_copy_last_draw(pLast, &holder, &view);
    if ((pBakeLights->flags & 1) != 0) calls.bake_light_cube_draw(1.0f, pBakeLights, &holder, &view, viewSlot, 1);
    gsys::EndView(event);
    MakeResult(event);
}

void ColorCopyPass::MakeResult(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    RmViewRecord& view = *event.pView;
    const RenderPassConfig& config = *event.pPipeline->pPassConfig;
    if ((pResult->flags & Result::Flag_Textures) != 0) {
        calls.color_copy_textures_draw(pTextures, event.pHolder, view.viewSlot, &config);
    }
    if ((pResult->flags & Result::Flag_Textures) != 0) {
        RenderViewCamera& camera = *view.pCameras;
        camera.flags46a |= RenderViewCamera::Flag46a_Started;
        ResultInput input;
        input.pLinearDepth = config.GetEntry(view.viewSlot).depthBuffer.linearDepth;
        input.pViewBlock = &camera.viewBlock;
        input.viewMatrix = camera.viewMatrix;
        calls.color_copy_result_draw(pValues, event.pHolder, view.viewSlot, &input);
    } else {
        pResult->isOn = pValues->flags & 1;
        std::memcpy(pResult->range, pValues->range, sizeof(pResult->range));
        pResult->scale = pValues->scale;
    }
    pResult->settingsOn = settingsOn;
    std::memcpy(&pResult->settings[0], settingsStart, sizeof(settingsStart));
    std::memcpy(&pResult->settings[4], settingsEnd, sizeof(settingsEnd));
    constexpr u32 kSwitch = 23;
    constexpr u32 kDebugBit = 6;
    pResult->flags6d = static_cast<u8>((pResult->flags6d & ~Result::Flag6d_Switch)
                                       | (GetSwitch(kSwitch, kDebugBit) ? Result::Flag6d_Switch : 0));
}

void ColorCopyPass::DrawMiddle(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    const u32 viewSlot = event.pView->viewSlot;
    if (pMiddleTextures != nullptr && pMiddleTextures->isOn == 1) {
        const u32 index = viewSlot < pMiddleTextures->viewCount ? viewSlot : 0;
        agl::record::FreeTexture(pMiddleTextures->pViews[index].pTexture);
    }
    calls.color_copy_middle_draw(pMiddle, event.pHolder, viewSlot, event.pView);
    calls.color_copy_texture_part_draw(pTexturePart, event.pHolder, viewSlot, event.pView);
    if (pOptional != nullptr && pOptional->isOn == 1) {
        calls.color_copy_optional_draw(pOptional, event.pHolder, viewSlot, event.pView);
    }
}

void ColorCopyPass::WaitForEvent(agl::DrawHolder& holder) {
    const engine::Calls& calls = engine::GetCalls();
    agl::GpuEventManager& manager = agl::GpuEventManager::Get();
    calls.lock_mutex(&eventMutex);
    if (eventIndex == NoEvent) {
        eventValue = static_cast<u32>(agl::GpuEventManager::TakeValue());
        eventIndex = static_cast<s16>(manager.TakeEvent());
    }
    calls.unlock_mutex(&eventMutex);
    manager.Wait(holder, static_cast<u16>(eventIndex), eventValue);
}

void ColorCopyPass::EndView(const ColorCopyEvent& event) {
    const u32 viewSlot = event.pView->viewSlot;
    CopyTarget(pCopy, event, viewSlot);
    const agl::ViewportBounds& bounds = event.pView->pCameraHolder->viewport;
    const f32 size[2] = {bounds.x1 - bounds.x0, bounds.y1 - bounds.y0};
    engine::GetCalls().color_copy_end_draw(pEnd->pDraw, event.pHolder, viewSlot, size);
    WaitForEvent(*event.pHolder);

    TexturePart::View& textures = pTexturePart->pViews[viewSlot < pTexturePart->viewCount ? viewSlot : 0];
    agl::record::FreeTexture(textures.pTextureA);
    agl::record::FreeTexture(textures.pTextureB);
    if (pPairs->pPairs == nullptr || pPairs->count <= static_cast<s32>(viewSlot)) return;
    for (void*& pTexture : pPairs->pPairs[viewSlot].pTextures) agl::record::FreeTexture(pTexture);
}

void ColorCopyPass::DrawSecond(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    RmViewRecord& view = *event.pView;
    if (event.phase == ColorCopyEvent::Phase_End) {
        CopyTarget(pSecondCopy, event, view.viewSlot);
        return;
    }
    if (event.phase != ColorCopyEvent::Phase_Draw) return;
    calls.color_copy_second_draw(pSecondCopy, event.pHolder, 0, secondArgument, view.pViewport, view.pViewport528);
    BeginView(event);
    if (AreLayersDrawn()) calls.color_copy_layers_draw(pSecondLayerDraw, event.pHolder, &view);
    gsys::EndView(event);
    constexpr u32 kSwitch = 24;
    constexpr u32 kDebugBit = 7;
    pSecondResult->flags6d = static_cast<u8>((pSecondResult->flags6d & ~Result::Flag6d_Switch)
                                             | (GetSwitch(kSwitch, kDebugBit) ? Result::Flag6d_Switch : 0));
}

void ColorCopyPass::Handle(const ColorCopyEvent& event) {
    if (event.kind == ColorCopyEvent::Kind_Second) return DrawSecond(event);
    if (event.kind != ColorCopyEvent::Kind_View) return;
    switch (event.phase) {
        case ColorCopyEvent::Phase_Draw: return DrawView(event);
        case ColorCopyEvent::Phase_Middle: return DrawMiddle(event);
        case ColorCopyEvent::Phase_End: return EndView(event);
        default: return;
    }
}

}  // namespace gsys
