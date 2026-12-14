#include "gsys/gsys_CameraAlpha.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Snapshot.h"

#include <cstring>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_BakeLightDraw.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ShadingRateImage.h"
#include "agl/agl_Layer.h"

namespace gsys {

namespace {

constexpr s32 kCopyKind = 0;

constexpr u32 kDebugOverride = 1u << 5;   // the switches are the debug word's bits

/// What the result's textures are drawn with
struct ResultInput {
    const void* pLinearDepth = nullptr;   // a texture sampler
    const agl::UniformBlock* pViewBlock = nullptr;
    nn::util::MatrixRowMajor4x3f viewMatrix{};
};
static_assert(sizeof(ResultInput) == 0x40);

bool AreLayersDrawn() {
    const CameraLayers& layers = *engine::pCameraLayers;
    return (layers.flags & CameraLayers::Flag_Draw) != 0;
}

void BeginView(const ColorCopyEvent& event) {
    const RmViewRecord& view = *event.pView;
    agl::record::BeginView(view.pViewport, *event.pHolder, view.pViewport528,
                           NN_UTIL_HAS_ANY(view.pCameras->flags46a, agl::ViewCameraFlag::ProjectionSign));
}

void EndView(const ColorCopyEvent& event) {
    if (event.pView->pViewport == nullptr) return;
    agl::record::PopTarget(*event.pHolder);
}

void SetTestState(agl::DrawHolder& holder) {
    constexpr u32 kBlendTargets = 0xf;
    constexpr u8 kDepthFunc = 5;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    state.flags = kBlendTargets;
    agl::record::Apply(state, holder);
    state.depthFunc = kDepthFunc;
    agl::record::Apply(state, holder);
}

}  // namespace

bool ColorCopyPass::GetSwitch(u32 switchBit, u32 debugBit) const {
    if ((debugFlags & kDebugOverride) != 0) return (debugFlags >> debugBit & 1) != 0;
    return (switches >> switchBit & 1) != 0;
}

void ColorCopyPass::CopyTarget(Copy& copy, const ColorCopyEvent& event, u32 viewSlot) {
    if (!copy.IsAsked(kCopyKind)) return;
    RenderPassConfigEntry& entry = event.pPipeline->pPassConfig->GetEntry(viewSlot);
    DrawColorCopy(&copy, *event.pHolder, kCopyKind, &entry.preToneBuffer, &entry.preToneViewport);
}

void ColorCopyPass::DrawView(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    DrawColorCopyFirst(pFirst, holder, &view);
    BeginView(event);
    if ((pState->flags & 1) != 0) SetTestState(holder);
    if (AreLayersDrawn()) DrawColorCopyLayers(pLayerDraw, holder, &view);
    if ((pCameraAlpha->flags & 1) != 0) {
        const auto& cameraAlpha = reinterpret_cast<const CameraAlphaRenderer&>(*pCameraAlpha);
        cameraAlpha.DrawDepthItems(holder, viewSlot, true);
        cameraAlpha.DrawColorItems(holder, viewSlot, nullptr, true);
    }
    if (pLast->count != 0) DrawColorCopyLast(pLast, holder, &view);
    if ((pBakeLights->flags & BakeLightDraw::Flag_InScene) != 0) {
        pBakeLights->Draw(holder, reinterpret_cast<const BakeLightDraw::Views&>(view), viewSlot, 1.0f, true);
    }
    gsys::EndView(event);
    MakeResult(event);
}

void ColorCopyPass::MakeResult(const ColorCopyEvent& event) {
    RmViewRecord& view = *event.pView;
    const RenderPassConfig& config = *event.pPipeline->pPassConfig;
    if ((pResult->flags & Result::Flag_Textures) != 0) {
        DrawColorCopyTextures(pTextures, *event.pHolder, view.viewSlot, &config);
    }
    if ((pResult->flags & Result::Flag_Textures) != 0) {
        RenderViewCamera& camera = *view.pCameras;
        camera.flags46a = camera.flags46a | agl::ViewCameraFlag::Used;
        ResultInput input;
        input.pLinearDepth = &config.GetEntry(view.viewSlot).depthBuffer.linearDepth;
        input.pViewBlock = &camera.viewBlock;
        input.viewMatrix = camera.viewMatrix;
        DrawColorCopyResult(pValues, *event.pHolder, view.viewSlot, &input);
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
    const u32 viewSlot = event.pView->viewSlot;
    if (pMiddleTextures != nullptr && pMiddleTextures->isOn == 1) {
        const u32 index = viewSlot < pMiddleTextures->viewCount ? viewSlot : 0;
        agl::record::FreeTexture(pMiddleTextures->pViews[index].pTexture);
    }
    DrawClosestSurfaces(pMiddle, *event.pHolder, viewSlot, event.pView);
    DrawTexturePart(pTexturePart, *event.pHolder, viewSlot, event.pView);
    if (pOptional != nullptr && pOptional->isOn == 1) {
        DrawShadingRateOverlay(*pOptional, *event.pHolder, viewSlot, *event.pView);
    }
    DrawCapture(event);
}

void ColorCopyPass::DrawCapture(const ColorCopyEvent& event) {
    constexpr u32 kMaxCaptureFrames = 10;
    agl::DrawHolder& holder = *event.pHolder;
    if (((captureFlags & CaptureFlag_Free) != 0 || (debugFlags & DebugFlag_CaptureStart) != 0) &&
        (debugFlags & DebugFlag_CaptureHold) == 0) {
        agl::record::FreeTexture(pCaptureTexture);
        captureFlags &= ~CaptureFlag_Free;
    }
    if ((captureFlags & CaptureFlag_Over) != 0) {
        captureFlags &= ~CaptureFlag_Unk5;
        captureFlags &= ~CaptureFlag_Over;
        captureFlags |= CaptureFlag_Free;
    }
    if ((captureFlags & CaptureFlag_Showing) != 0 || (debugFlags & DebugFlag_CaptureHold) != 0) {
        if (pCaptureTexture != nullptr) {
            agl::DrawState state;
            agl::record::Initialize(state);
            state.depthTest = 0;
            state.depthWrite = 0;
            state.flags &= ~nn::util::ToUnderlying(agl::DrawState::BlendTarget::Target0);
            agl::record::Apply(state, holder);
            agl::record::Sampler sampler(true);
            sampler.Set(pCaptureTexture);
            BeginView(event);
            DrawFullTexture(holder, sampler.Get(), {});
            gsys::EndView(event);
            // (with the debug word's bit 26 the game formats the frame and the count into a string on the stack, which
            // nothing reads)
        }
        ++captureFrame;
        if (captureFrame > kMaxCaptureFrames || captureCount <= captureFrame) {
            captureFlags &= ~CaptureFlag_Showing;
            captureFlags |= CaptureFlag_Over;
        }
    }
    if ((captureFlags & CaptureFlag_Start) == 0 && (debugFlags & DebugFlag_CaptureStart) == 0) return;
    if (pCaptureTexture == nullptr) {
        const agl::TextureData& picture = agl::record::GetShown(*event.pView->pViewport->GetRenderTargetColor(0));
        agl::DynamicTextureDesc desc;
        desc.pName = "capture";
        desc.format = picture.format;
        desc.type = 1;
        desc.width = picture.shape.width > 1 ? picture.shape.width : 1u;
        desc.height = picture.shape.type == agl::DynamicTextureShape::Type_1dArray ? picture.shape.height
                      : picture.shape.height > 1                                    ? picture.shape.height
                                                                                     : 1u;
        desc.unk30 = 4;
        pCaptureTexture = agl::record::AllocateKeptTexture(desc, engine::TexturePlace::ColorCopyCapture);
        if (pCaptureTexture != nullptr) {
            CopyTexture(picture, holder, *pCaptureTexture);
            captureCount = 1;
            captureFrame = 0;
            if (hasNextCaptureCount == 1) {
                hasNextCaptureCount = 0;
                captureCount = nextCaptureCount;
            }
        }
    }
    if ((captureFlags & CaptureFlag_Start) == 0) return;
    captureFlags &= ~CaptureFlag_Start;
    captureFlags |= CaptureFlag_Showing;
}

void ColorCopyPass::EndView(const ColorCopyEvent& event) {
    const u32 viewSlot = event.pView->viewSlot;
    CopyTarget(*pCopy, event, viewSlot);
    const agl::ViewportBounds& bounds = event.pView->pCameraHolder->viewport.bounds;
    const f32 size[2] = {bounds.x1 - bounds.x0, bounds.y1 - bounds.y0};
    if (pEnd->pDraw->IsDrawn(viewSlot)) DrawColorCopyEnd(pEnd->pDraw, *event.pHolder, viewSlot, size);
    endEvent.Wait(*event.pHolder);

    TexturePart::View& textures = pTexturePart->pViews[viewSlot < pTexturePart->viewCount ? viewSlot : 0];
    agl::record::FreeTexture(textures.pTextureA);
    agl::record::FreeTexture(textures.pTextureB);
    if (pPairs->pPairs == nullptr || pPairs->count <= static_cast<s32>(viewSlot)) return;
    for (void*& pTexture : pPairs->pPairs[viewSlot].pTextures) agl::record::FreeTexture(pTexture);
}

void ColorCopyPass::DrawSecond(const ColorCopyEvent& event) {
    RmViewRecord& view = *event.pView;
    if (event.phase == ColorCopyEvent::Phase_End) {
        CopyTarget(*pSecondCopy, event, view.viewSlot);
        return;
    }
    if (event.phase != ColorCopyEvent::Phase_Draw) return;
    if (pSecondCopy->IsAsked(kCopyKind)) DrawSecondColorCopy(pSecondCopy, *event.pHolder, kCopyKind, secondArgument, view.pViewport, view.pViewport528);
    BeginView(event);
    if (AreLayersDrawn()) DrawColorCopyLayers(pSecondLayerDraw, *event.pHolder, &view);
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
