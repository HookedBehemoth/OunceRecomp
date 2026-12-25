#include "gsys/gsys_CameraAlpha.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_Snapshot.h"

#include <cstring>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_BakeLightDraw.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_EnvLightGather.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ShadingRateImage.h"
#include "agl/agl_Layer.h"
#include "agl/agl_PrimitiveDraw.h"
#include "sead/sead_Frustum.h"

namespace gsys {

namespace {

constexpr s32 kCopyKind = 0;


/// What the result's textures are drawn with
bool AreLayersDrawn() {
    return nn::util::HasAny(agl::lyr::s_pLayerRenderer->flags, agl::lyr::LayerRendererFlag::Draw);
}

void BeginView(const ColorCopyEvent& event) {
    const RmViewRecord& view = *event.pView;
    agl::record::BeginView(view.pViewport, *event.pHolder, view.pViewport528,
                           NN_UTIL_HAS_ANY(view.pCameras->flags, agl::ViewCameraFlag::ProjectionSign));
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

/// The corner of the viewport (its first corner as the rotation sees it) in the buffer's physical area (f_802712b0)
nn::util::Float2 GetPhysicalCorner(const agl::Viewport& viewport, const agl::RenderBuffer& buffer) {
    const agl::ViewportBounds& b = viewport.bounds;
    const f32 width = buffer.GetVirtualWidth();
    const f32 height = buffer.GetVirtualHeight();
    f32 x = b.x0;
    f32 y = b.y0;
    switch (b.mode) {
    case sead::DeviceRotation::kRot90:
        x = b.y0;
        y = height - (b.x1 + b.x0) + b.x0;
        break;
    case sead::DeviceRotation::kRot270:
        x = width - (b.y1 + b.y0) + b.y0;
        y = b.x0;
        break;
    case sead::DeviceRotation::kRot180:
        x = width - (b.x1 + b.x0) + b.x0;
        y = height - (b.y1 + b.y0) + b.y0;
        break;
    case sead::DeviceRotation::kFlipX:
        x = width - (b.x1 + b.x0) + b.x0;
        break;
    case sead::DeviceRotation::kFlipY:
        y = height - (b.y1 + b.y0) + b.y0;
        break;
    default:
        break;
    }
    const f32 (&area)[4] = buffer.GetPhysicalArea();
    const f32 u = x / width;
    const f32 v = y / height;
    return {area[0] + (area[2] - area[0]) * u, area[1] + (area[3] - area[1]) * v};
}

/// The viewport part's size in the buffer's physical area, its sides as the rotation sees them (f_834a7d50)
nn::util::Float2 GetPhysicalSize(const agl::Viewport& viewport, const agl::RenderBuffer& buffer) {
    const agl::ViewportBounds& b = viewport.bounds;
    f32 x = b.x1 - b.x0;
    f32 y = b.y1 - b.y0;
    if (b.mode == sead::DeviceRotation::kRot90 || b.mode == sead::DeviceRotation::kRot270) {
        const f32 width = x;
        x = y;
        y = width;
    }
    const f32 (&area)[4] = buffer.GetPhysicalArea();
    const f32 u = x / buffer.GetVirtualWidth();
    const f32 v = y / buffer.GetVirtualHeight();
    return {(area[2] - area[0]) * u, (area[3] - area[1]) * v};
}

/// The buffer's whole area as a viewport, set
agl::Viewport SetWholeViewport(agl::DrawHolder& holder, const agl::RenderBuffer& buffer) {
    agl::Viewport whole;
    whole.vtable = agl::record::GetViewportVirtuals();
    whole.bounds = agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), agl::s_ViewportMode);
    agl::record::SetViewport(whole, holder, buffer);
    return whole;
}

/// No depth, target 0 not blended, the channels of the mask written
void ApplyCopyState(agl::DrawHolder& holder, u32 channels) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask = (state.colorMask & ~0xfu) | channels;
    agl::record::Apply(state, holder);
}

}  // namespace

void ColorCopyPass::Copy::Draw(agl::DrawHolder& holder, u32 kind, const agl::RenderBuffer& source,
                               const agl::Viewport*) {
    constexpr u32 kRgb = 7;
    if (static_cast<s32>(kind) != askedKind) return;
    agl::record::Sampler sampler(true);
    sampler.Set(&source.GetRenderTargetColor(0)->texture);

    const agl::Viewport whole = SetWholeViewport(holder, buffer);
    ApplyCopyState(holder, kRgb);

    // (the scale and its translation written as the game computes them)
    const f32 (&area)[4] = source.GetPhysicalArea();
    const f32 sourceWidth = area[2] - area[0];
    const f32 sourceHeight = area[3] - area[1];
    const agl::ViewportBounds& part = viewport.bounds;
    f32 partWidth = part.x1 - part.x0;
    f32 partHeight = part.y1 - part.y0;
    const bool turned = part.mode == sead::DeviceRotation::kRot90 || part.mode == sead::DeviceRotation::kRot270;
    if (turned) {
        const f32 x = partWidth;
        partWidth = partHeight;
        partHeight = x;
    }
    const nn::util::Float2 corner = GetPhysicalCorner(viewport, source);
    const nn::util::Float2 texScale = {(partWidth * sourceWidth) / (source.GetVirtualWidth() * sourceWidth),
                                       (partHeight * sourceHeight) / (source.GetVirtualHeight() * sourceHeight)};
    const nn::util::Float2 texTrans = {(corner.x / sourceWidth - 0.5f) / texScale.x + 0.5f,
                                       (0.5f - corner.y / sourceHeight) / texScale.y - 0.5f};
    const agl::DynamicTextureShape& sourceShape = sampler.Get().shape;
    const f32 scale[2] = {static_cast<f32>(shape.GetShownWidth()) / static_cast<f32>(sourceShape.GetShownWidth()),
                          static_cast<f32>(shape.GetShownHeight()) / static_cast<f32>(sourceShape.GetShownHeight())};
    agl::record::BeginTargets(buffer, holder);
    constexpr f32 kPosition[2] = {};   // (the game's zero vector)
    agl::record::DrawTextureWithValues(holder, &sampler.Get(), &whole, &texScale, &texTrans, scale, kPosition, 0.0f);
    buffer.UnbindFrame(holder);
    askedKind = -1;
}

void ColorCopyPass::Copy::DrawInvertedAlpha(agl::DrawHolder& holder, u32 kind, const agl::ShaderProgramArchive& programs,
                                            const agl::RenderBuffer& source, const agl::Viewport*) {
    constexpr u32 kAlpha = 8;
    static const char* const s_pProgramName = "invert_alpha";
    if (static_cast<s32>(kind) != askedKind) return;
    agl::record::Sampler sampler(true);
    sampler.Set(&source.GetRenderTargetColor(0)->texture);
    const agl::Viewport whole = SetWholeViewport(holder, buffer);
    const agl::ShaderProgram* pProgram = programs.GetProgram(&s_pProgramName);
    if (pProgram == nullptr) engine::Fatal("the colour copy's archive has no invert_alpha");
    const agl::ShaderProgram& program = *pProgram;
    agl::record::BindProgram(program, holder);
    ApplyCopyState(holder, kAlpha);
    agl::record::BindTexture(program, holder, 0, sampler.Get());

    // (written as the game computes them)
    const f32 (&area)[4] = source.GetPhysicalArea();
    const f32 sourceWidth = area[2] - area[0];
    const f32 sourceHeight = area[3] - area[1];
    const nn::util::Float2 size = GetPhysicalSize(viewport, source);
    const nn::util::Float2 corner = GetPhysicalCorner(viewport, source);
    const nn::util::Float2 texScale = {size.x / sourceWidth, size.y / sourceHeight};
    const nn::util::Float2 texTrans = {(corner.x / sourceWidth - 0.5f) / texScale.x + 0.5f,
                                       (0.5f - corner.y / sourceHeight) / texScale.y - 0.5f};

    // the unit rectangle scaled to the copy's size (the texture's size times the copy's over it) and placed at the
    // whole viewport's corner, through the viewport's projection
    const agl::ViewportBounds& b = whole.bounds;
    const agl::DynamicTextureShape& sourceShape = sampler.Get().shape;
    const f32 sourceShownWidth = static_cast<f32>(sourceShape.GetShownWidth());
    const f32 sourceShownHeight = static_cast<f32>(sourceShape.GetShownHeight());
    const f32 scaleX = sourceShownWidth * static_cast<f32>(shape.GetShownWidth()) / sourceShownWidth;
    const f32 scaleY = sourceShownHeight * static_cast<f32>(shape.GetShownHeight()) / sourceShownHeight;
    const f32 x = nn::util::math::fma(scaleX - (b.x0 + b.x1), 0.5f, b.x0);
    const f32 y = -nn::util::math::fma(scaleY - (b.y0 + b.y1), 0.5f, b.y0);
    const f32 halfWidth = (b.x1 - b.x0) * 0.5f;
    const f32 halfHeight = (b.y1 - b.y0) * 0.5f;
    sead::OrthoProjection projection(0.0f, 1.0f, halfHeight, -halfHeight, -halfWidth, halfWidth);
    const nn::util::MatrixRowMajor4x4f& view = projection.GetProjectionMatrix(agl::GetGraphicsDepthMode());
    const f32 columnX[4] = {scaleX, 0.0f, 0.0f, x};
    const f32 columnY[4] = {0.0f, scaleY, 0.0f, y};
    nn::util::MatrixRowMajor4x4f matrix;
    for (s32 row = 0; row < 4; row++) {
        const f32* p = view.m[row];
        for (s32 i = 0; i < 4; i++) {
            const f32 last = i == 3 ? p[3] : 0.0f;
            matrix.m[row][i] = nn::util::math::fma(0.0f, p[2], nn::util::math::fma(columnY[i], p[1], nn::util::math::fma(columnX[i], p[0], last)));
        }
    }
    agl::record::SetConstantVec2(program, holder, agl::InvertAlphaConstant::TexScale, texScale);
    agl::record::SetConstantFloat(program, holder, agl::InvertAlphaConstant::TexRotate, 0.0f);
    agl::record::SetConstantVec2(program, holder, agl::InvertAlphaConstant::TexTrans, texTrans);
    agl::record::SetConstantMatrix44(program, holder, agl::InvertAlphaConstant::ProjViewWorld, matrix);

    agl::record::BeginTargets(buffer, holder, &whole, 0);
    const agl::VertexArray& shape = agl::record::GetShapeVertexArrays().quadPositions;
    agl::record::BindVertexStates(shape, holder);
    agl::record::BindVertexBuffers(shape, holder);
    const auto& mesh = agl::record::GetShapeMeshes().quad.triangles;
    agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
    buffer.UnbindFrame(holder);
    agl::record::BarrierStages stages;
    stages.flags = agl::record::BarrierStages::Fragments;
    stages.shaderFlags = 0;
    agl::record::Barrier(buffer, holder, stages);
}

bool ColorCopyPass::GetSwitch(u32 switchBit, u32 debugBit) const {
    if (NN_UTIL_HAS_ANY(debugFlags, ColorCopyDebugFlag::Switches)) return (nn::util::ToUnderlying(debugFlags) >> debugBit & 1) != 0;
    return (switches >> switchBit & 1) != 0;
}

void ColorCopyPass::CopyTarget(Copy& copy, const ColorCopyEvent& event, u32 viewSlot) {
    if (!copy.IsAsked(kCopyKind)) return;
    RenderPassConfigEntry& entry = event.pPipeline->pPassConfig->GetEntry(viewSlot);
    copy.Draw(*event.pHolder, kCopyKind, entry.preToneBuffer, &entry.preToneViewport);
}

void ColorCopyPass::DrawView(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    pFirst->Draw(holder, view);
    BeginView(event);
    if ((pState->flags & 1) != 0) SetTestState(holder);
    if (AreLayersDrawn()) pLights->DrawDebug(holder, view);
    if ((pCameraAlpha->flags & 1) != 0) {
        const auto& cameraAlpha = reinterpret_cast<const CameraAlphaRenderer&>(*pCameraAlpha);
        cameraAlpha.DrawDepthItems(holder, viewSlot, true);
        cameraAlpha.DrawColorItems(holder, viewSlot, nullptr, true);
    }
    if (pLast->count != 0) pLast->DrawFrustums(holder, view);
    if (NN_UTIL_HAS_ANY(pBakeLights->flags, BakeLightDrawFlag::InScene)) {
        pBakeLights->Draw(holder, reinterpret_cast<const BakeLightDraw::Views&>(view), viewSlot, 1.0f, true);
    }
    gsys::EndView(event);
    MakeResult(event);
}

void ColorCopyPass::MakeResult(const ColorCopyEvent& event) {
    RmViewRecord& view = *event.pView;
    const RenderPassConfig& config = *event.pPipeline->pPassConfig;
    if (NN_UTIL_HAS_ANY(pResult->flags, ColorCopyResultFlag::Textures)) {
        pTextures->Draw(*event.pHolder, view.viewSlot, config);
    }
    if (NN_UTIL_HAS_ANY(pResult->flags, ColorCopyResultFlag::Textures)) {
        RenderViewCamera& camera = *view.pCameras;
        camera.flags = camera.flags | agl::ViewCameraFlag::Used;
        ResultInput input;
        input.pLinearDepth = &config.GetEntry(view.viewSlot).depthBuffer.rawDepth;
        input.pViewBlock = &camera.viewBlock;
        input.viewMatrix = camera.viewMatrix;
        pValues->Draw(*event.pHolder, view.viewSlot, input);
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
    pResult->flags6d =
        (pResult->flags6d & ~ColorCopyResultFlag6d::Switch) |
        (GetSwitch(kSwitch, kDebugBit) ? ColorCopyResultFlag6d::Switch : ColorCopyResultFlag6d::None);
}

void ColorCopyPass::DrawMiddle(const ColorCopyEvent& event) {
    const u32 viewSlot = event.pView->viewSlot;
    if (pMiddleTextures != nullptr && pMiddleTextures->isOn == 1) {
        const u32 index = viewSlot < pMiddleTextures->viewCount ? viewSlot : 0;
        agl::record::FreeTexture(pMiddleTextures->pViews[index].pTexture);
    }
    pMiddle->Draw(*event.pHolder, viewSlot, *event.pView);
    pTexturePart->DrawModels(*event.pHolder, viewSlot, *event.pView);
    if (pOptional != nullptr && pOptional->isOn == 1) {
        DrawShadingRateOverlay(*pOptional, *event.pHolder, viewSlot, *event.pView);
    }
    DrawCapture(event);
}

void ColorCopyPass::DrawCapture(const ColorCopyEvent& event) {
    constexpr u32 kMaxCaptureFrames = 10;
    agl::DrawHolder& holder = *event.pHolder;
    if ((NN_UTIL_HAS_ANY(captureFlags, ColorCopyCaptureFlag::Free) || NN_UTIL_HAS_ANY(debugFlags, ColorCopyDebugFlag::CaptureStart)) &&
        !NN_UTIL_HAS_ANY(debugFlags, ColorCopyDebugFlag::CaptureHold)) {
        agl::record::FreeTexture(pCaptureTexture);
        captureFlags = captureFlags & ~ColorCopyCaptureFlag::Free;
    }
    if (NN_UTIL_HAS_ANY(captureFlags, ColorCopyCaptureFlag::Over)) {
        captureFlags = captureFlags & ~ColorCopyCaptureFlag::Unk5;
        captureFlags = captureFlags & ~ColorCopyCaptureFlag::Over;
        captureFlags = captureFlags | ColorCopyCaptureFlag::Free;
    }
    if (NN_UTIL_HAS_ANY(captureFlags, ColorCopyCaptureFlag::Showing) || NN_UTIL_HAS_ANY(debugFlags, ColorCopyDebugFlag::CaptureHold)) {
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
            captureFlags = captureFlags & ~ColorCopyCaptureFlag::Showing;
            captureFlags = captureFlags | ColorCopyCaptureFlag::Over;
        }
    }
    if (!NN_UTIL_HAS_ANY(captureFlags, ColorCopyCaptureFlag::Start) && !NN_UTIL_HAS_ANY(debugFlags, ColorCopyDebugFlag::CaptureStart)) return;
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
        desc.flags = agl::DynamicTextureDescFlag::Unk2;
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
    if (!NN_UTIL_HAS_ANY(captureFlags, ColorCopyCaptureFlag::Start)) return;
    captureFlags = captureFlags & ~ColorCopyCaptureFlag::Start;
    captureFlags = captureFlags | ColorCopyCaptureFlag::Showing;
}

void ColorCopyPass::EndView(const ColorCopyEvent& event) {
    const u32 viewSlot = event.pView->viewSlot;
    CopyTarget(*pCopy, event, viewSlot);
    const agl::ViewportBounds& bounds = event.pView->pCameraHolder->viewport.bounds;
    const f32 size[2] = {bounds.x1 - bounds.x0, bounds.y1 - bounds.y0};
    if (pEnd->pDraw->IsDrawn(viewSlot)) pEnd->pDraw->Draw(*event.pHolder, viewSlot, size);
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
    if (pSecondCopy->IsAsked(kCopyKind)) pSecondCopy->DrawInvertedAlpha(*event.pHolder, kCopyKind, secondPrograms, *view.pViewport, view.pViewport528);
    BeginView(event);
    if (AreLayersDrawn()) pSecondLights->DrawDebug(*event.pHolder, view);
    gsys::EndView(event);
    constexpr u32 kSwitch = 24;
    constexpr u32 kDebugBit = 7;
    pSecondResult->flags6d =
        (pSecondResult->flags6d & ~ColorCopyResultFlag6d::Switch) |
        (GetSwitch(kSwitch, kDebugBit) ? ColorCopyResultFlag6d::Switch : ColorCopyResultFlag6d::None);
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

void ColorCopyPass::Markers::Draw(agl::DrawHolder& holder, u32 viewSlot, const f32 (&size)[2]) {
    constexpr nn::util::Float4 kColors[] = {{1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f},
                                            {1.0f, 0.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 1.0f, 1.0f}};
    constexpr s32 kColorCount = sizeof(kColors) / sizeof(kColors[0]);
    constexpr f32 kHalfLength = 0.04f;
    constexpr f32 kLineWidth = 3.0f;
    constexpr f32 kFirstBar = 0.975f;
    constexpr f32 kBarStep = -0.05f;
    constexpr f32 kBarWidth = 2.0f;
    constexpr f32 kBarHeight = 0.05f;
    const View& view = GetView(viewSlot);
    if (view.count < 1 || (isDrawn & 1) == 0) return;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    agl::record::Apply(state, holder);
    nn::util::Float4 colors[kColorCount];
    for (s32 i = 0; i < kColorCount; i++) colors[i] = kColors[i];

    nn::os::LockMutex(&mutex);
    const nn::util::MatrixRowMajor4x3f& identity = sead::Frustum::kIdentity43;
    const nn::util::MatrixRowMajor4x4f& identityProjection = sead::Frustum::kIdentity44;
    const f32 halfWidth = kHalfLength / (size[0] / size[1]);   // (as long as the vertical half, on the screen)
    f32 barY = kFirstBar;
    s32 colorIndex = 0;
    for (s32 i = 0; i < view.count; i++) {
        const Marker& marker = *view.ppMarkers[i];
        const f32 x = nn::util::math::fma(marker.position.x, 2.0f, -1.0f);
        const f32 y = nn::util::math::fma(-marker.position.y, 2.0f, 1.0f);
        agl::record::SetImmMatrices(holder, identity, identityProjection);
        const nn::util::Float4& color = colors[colorIndex];
        agl::record::DrawImmLine(kLineWidth, holder, {x - halfWidth, y, 0.0f}, {halfWidth + x, y + 0.0f, 0.0f}, color);
        agl::record::DrawImmLine(kLineWidth, holder, {x, y + -kHalfLength, 0.0f}, {x + 0.0f, y + kHalfLength, 0.0f}, color);
        nn::util::MatrixRowMajor4x3f bar = identity;
        bar.m[0][0] = kBarWidth;
        bar.m[0][1] = 0.0f;
        bar.m[0][3] = 0.0f;
        bar.m[1][0] = 0.0f;
        bar.m[1][1] = kBarHeight;
        bar.m[1][3] = barY;
        bar.m[2][0] = 0.0f;
        bar.m[2][1] = 0.0f;
        bar.m[2][3] = 0.0f;
        agl::record::DrawColorSphere(holder, color, bar, identityProjection);
        // (the game makes the marker's text here, which nothing shows)
        barY += kBarStep;
        colorIndex = (colorIndex + 1) % kColorCount;
    }
    nn::os::UnlockMutex(&mutex);
}

void ColorCopyPass::ClosestSurfaces::Draw(agl::DrawHolder& holder, u32, RmViewRecord& view) const {
    constexpr u32 kOffsetState = 1u << 1;
    constexpr u32 kModels = 1u << 2;
    constexpr u32 kDepthTested = 1u << 5;
    constexpr u8 kBlendConstant = 0x61;            // (the source and the destination of the blend: the constant's
    constexpr u8 kBlendOneMinusConstant = 0x64;    // colour and one minus it)
    constexpr u32 kItems = 0x40000;
    constexpr u32 kPassByte = 1;
    constexpr s32 kTable = 25;
    constexpr PassWord kKeyFlags = PassWord::NoBlendClass | PassWord::NoStateWrites;
    if ((flags & (kOffsetState | kModels)) == 0) return;
    const u8 depthTest = (flags & kDepthTested) != 0 ? 1 : 0;
    if ((flags & kOffsetState) != 0) {
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = depthTest;
        state.depthWrite = 0;
        state.flags |= 1u;
        state.cullMode = 0;
        state.polygonOffset |= nn::util::ToUnderlying(agl::DrawState::PolygonOffsetFlag::Enable);
        agl::record::Apply(state, holder);
    }
    if ((flags & kModels) == 0) return;
    const auto drawModels = [&](const f32 (&color)[4], bool isWire, const char* pName) {
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = depthTest;
        state.depthWrite = 0;
        state.cullMode = 0;
        if (isWire) {
            state.polygonMode = static_cast<u8>(nn::gfx::PolygonMode::Line);
            state.polygonModeBack = static_cast<u8>(nn::gfx::PolygonMode::Line);
        }
        state.flags |= 1u;
        agl::DrawStateBlend& blend = state.blend[0];
        blend.srcColor = blend.srcAlpha = kBlendConstant;
        blend.dstColor = blend.dstAlpha = kBlendOneMinusConstant;
        for (s32 i = 0; i < 4; i++) state.blendColor[i] = color[i];
        agl::record::Apply(state, holder);
        const PassCallKey call = scene::MakeKey(pName, view.pQueues[0], kItems, kPassByte, kTable, kKeyFlags);
        DrawPassKey(view, holder, call);
    };
    constexpr f32 kYellow[4] = {1.0f, 1.0f, 0.0f, 1.0f};
    constexpr f32 kRed[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    drawModels(kYellow, false, "Model(Poly/Opa)");
    drawModels(kRed, true, "Model(Wire/Opa)");
}

void ColorCopyPass::TexturePart::DrawModels(agl::DrawHolder& holder, u32, RmViewRecord& view) const {
    constexpr u32 kOn = (1u << 3) | (1u << 4);
    constexpr u32 kProbeItemsShift = 4;
    constexpr u32 kDepthTestShift = 7;
    constexpr u32 kDepthWriteShift = 8;
    constexpr u32 kItems = 0x20000;
    constexpr u32 kProbeItems = 1u << 21;
    constexpr u8 kBlendConstant = 0x61;
    constexpr u8 kBlendOneMinusConstant = 0x64;
    constexpr u32 kPassByte = 1;
    constexpr s32 kTable = 25;
    constexpr PassWord kKeyFlags = PassWord::NoBlendClass | PassWord::NoStateWrites;
    const u32 shown = flags;
    if ((shown & kOn) == 0) return;
    const u8 depthTest = (shown >> kDepthTestShift) & 1;
    const u32 itemMask = kItems | ((shown >> kProbeItemsShift) & 1 ? kProbeItems : 0u);
    scene::BeginView(holder, view);
    const auto setColor = [](agl::DrawState& state, f32 r, f32 g, f32 b) {
        state.blendColor[0] = r;
        state.blendColor[1] = g;
        state.blendColor[2] = b;
        state.blendColor[3] = 1.0f;
    };
    const auto setBlend = [](agl::DrawState& state) {
        state.flags |= 1u;
        agl::DrawStateBlend& blend = state.blend[0];
        blend.srcColor = blend.srcAlpha = kBlendConstant;
        blend.dstColor = blend.dstAlpha = kBlendOneMinusConstant;
    };

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthWrite = (shown >> kDepthWriteShift) & 1;
    setBlend(state);
    state.depthTest = depthTest;
    PassCallKey call = scene::MakeKey("Model(Poly/Opa)", view.pQueues[0], itemMask, kPassByte, kTable, kKeyFlags);
    if (shownFaces < 2) {
        setColor(state, 1.0f, 1.0f, 0.0f);
        state.cullMode = static_cast<u8>(nn::gfx::Face::Back);
        agl::record::Apply(state, holder);
        DrawPassKey(view, holder, call);
    }
    if ((shownFaces & ~2u) == 0) {
        setColor(state, 1.0f, 0.0f, 0.0f);
        state.cullMode = static_cast<u8>(nn::gfx::Face::Front);
        agl::record::Apply(state, holder);
        DrawPassKey(view, holder, call);
    }

    agl::record::Initialize(state);
    state.depthWrite = 0;
    state.polygonMode = static_cast<u8>(nn::gfx::PolygonMode::Line);
    state.polygonModeBack = static_cast<u8>(nn::gfx::PolygonMode::Line);
    state.cullMode = 0;
    setBlend(state);
    setColor(state, 0.0f, 0.0f, 1.0f);
    state.depthTest = depthTest;
    agl::record::Apply(state, holder);
    call = scene::MakeKey("Model(Wire/Opa)", view.pQueues[0], itemMask, kPassByte, kTable, kKeyFlags);
    DrawPassKey(view, holder, call);
    scene::EndView(holder, view);
}

void ColorCopyPass::AfterEffectDepth::Draw(agl::DrawHolder& holder, RmViewRecord& view) const {
    constexpr u32 kTable = 0xe;
    constexpr u32 kAllItems = 0xffffffffu;
    constexpr u32 kPassByte = 1;
    constexpr s32 kPassTable = 0xe;
    if (pQueue->recordCount < 1) return;
    scene::BeginView(holder, view);
    view.WriteTextureTable(kTable);
    const PassCallKey call = scene::MakeKey("Model(AfterEffectZOnly)", *pQueue, kAllItems, kPassByte, kPassTable, PassWord::RegisterQueue);
    DrawPassKey(view, holder, call);
    scene::EndView(holder, view);
}

void ColorCopyPass::BlurTextureDraw::Draw(agl::DrawHolder& holder, u32 viewSlot, const RenderPassConfig& config) const {
    if ((flags & 1) == 0) return;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    agl::record::Apply(state, holder);
    const agl::ShaderProgram& program = *pProgram;
    agl::record::BindProgram(program, holder);
    agl::record::Sampler sampler(true);
    sampler.Set(&config.GetEntry(viewSlot).blurTextureA);
    agl::record::BindTexture(program, holder, 0, sampler.Get());
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlockAt(block, holder, program.pUniformLocations[0].location, 0);
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);
    const agl::IndexStream& mesh = agl::record::GetShapeMeshes().screenQuad.triangles;
    agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
}

void ColorCopyPass::Values::Draw(agl::DrawHolder& holder, u32, const ResultInput& input) const {
    struct Uniforms {
        nn::util::Float3 viewPosition;   // the player's, in the view
        f32 range[2];
        f32 scale;
    };
    static_assert(sizeof(Uniforms) == 0x18);
    if ((flags & 1) == 0) return;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 1;
    agl::record::Apply(state, holder);
    const agl::ShaderProgram& program = *pProgram;
    agl::record::BindProgram(program, holder);
    agl::record::BindTexture(program, holder, 0, const_cast<agl::TextureSamplerData&>(*input.pLinearDepth));
    const nn::util::Float3& player = s_pEnvPlayer->position;
    const nn::util::MatrixRowMajor4x3f& m = input.viewMatrix;
    const auto transform = [&](s32 row) {
        return m.m[row][3] + player.x * m.m[row][0] + player.y * m.m[row][1] + player.z * m.m[row][2];
    };
    Uniforms uniforms;
    uniforms.viewPosition = {transform(0), transform(1), transform(2)};
    uniforms.range[0] = range[0];
    uniforms.range[1] = range[1];
    uniforms.scale = scale;
    agl::UniformBlock* pBlock = nullptr;
    agl::UniformRing::Allocate(pBlock, &uniforms, sizeof(uniforms));
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlockAt(*pBlock, holder, program.GetUniformBlockLocation(1), 0);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlockAt(*input.pViewBlock, holder, program.pUniformLocations[0].location, 0);
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);
    const agl::IndexStream& mesh = agl::record::GetShapeMeshes().screenQuad.triangles;
    agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
}

}  // namespace gsys
