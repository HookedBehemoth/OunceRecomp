#include "agl/agl_Layer.h"

#include "agl/agl_Capture.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_GameLayer.h"
#include <utility>

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_DynamicResolution.h"
#include "gsys/gsys_Layer3D.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/os/os_Thread.h"

namespace agl::lyr {

namespace {

constexpr s32 kNoList = -1;
constexpr u32 kProfilerColor = 3;
constexpr u32 kClearMask = 1u << 0 | 1u << 8 | 1u << 16 | 1u << 24;
constexpr u32 kClearStencil = 0xff;
constexpr usize kVtableHeader = 0x10;
constexpr char kRendererName[] = "agl::lyr::Renderer";
constexpr s32 kLayer3DStepCount = 11;
constexpr s32 kLayer3DSkippedStep = 1;
constexpr s32 kLayer3DProfiledStep = 2;
constexpr u32 kClearFlagDepthShift = 8;

void EndProfiler() {
    LayerProfiler* pProfiler = s_pLayerProfiler;
    if (pProfiler == nullptr || !NN_UTIL_HAS_ANY(pProfiler->flags, LayerProfilerFlag::On)) return;
    if (pProfiler->state == LayerProfiler::State_Stopped) return;
    LayerProfilerListener* pListener = pProfiler->GetListener();
    if (pListener == nullptr) return;
    pListener->EndWorkerSection(engine::WorkerIndex());
}

/// Where the step's viewport lies in the target, turned as the viewport says
Viewport CalcTargetArea(const Viewport& viewport, const RenderBuffer& target) {
    const ViewportBounds& bounds = viewport.bounds;
    const f32 width = target.GetVirtualWidth();
    const f32 height = target.GetVirtualHeight();
    f32 drawnWidth = bounds.x1 - bounds.x0;
    f32 drawnHeight = bounds.y1 - bounds.y0;
    const f32 sumX = bounds.x1 + bounds.x0;
    const f32 sumY = bounds.y1 + bounds.y0;
    f32 x = bounds.x0;
    f32 y = bounds.y0;
    switch (bounds.mode) {
        case sead::DeviceRotation::kRot90:
            x = bounds.y0;
            y = (height - sumX) + bounds.x0;
            break;
        case sead::DeviceRotation::kRot270:
            x = (bounds.y0 + width) - sumY;
            y = bounds.x0;
            break;
        case sead::DeviceRotation::kRot180:
            x = (width - sumX) + bounds.x0;
            y = (bounds.y0 + height) - sumY;
            break;
        case sead::DeviceRotation::kFlipX: x = (width - sumX) + bounds.x0; break;
        case sead::DeviceRotation::kFlipY: y = (bounds.y0 + height) - sumY; break;
        default: break;
    }
    if (bounds.mode == sead::DeviceRotation::kRot90 || bounds.mode == sead::DeviceRotation::kRot270) {
        std::swap(drawnWidth, drawnHeight);
    }

    const f32* pPart = target.GetPhysicalArea();
    const f32 partWidth = pPart[2] - pPart[0];
    const f32 partHeight = pPart[3] - pPart[1];
    Viewport area;
    area.vtable = record::GetViewportVirtuals();
    area.bounds.x0 = (x * partWidth) / width + pPart[0];
    area.bounds.y0 = (y * partHeight) / height + pPart[1];
    area.bounds.x1 = (partWidth * drawnWidth) / width + area.bounds.x0;
    area.bounds.y1 = (partHeight * drawnHeight) / height + area.bounds.y0;
    area.bounds.mode = agl::s_ViewportMode;
    return area;
}

void ApplyCopyState(DrawHolder& holder) {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    record::Apply(state, holder);
}

/// The whole texture on the area
void CopyToArea(DrawHolder& holder, TextureSamplerData& sampler, const Viewport& area) {
    const DynamicTextureShape& shape = sampler.shape;
    constexpr u16 k2dArray = 3;
    const u32 least = shape.type == k2dArray ? shape.height : 1u;
    const f32 scale[2] = {(area.bounds.x1 - area.bounds.x0) / static_cast<f32>(nn::util::Max<u32>(shape.width, 1)),
                          (area.bounds.y1 - area.bounds.y0) / static_cast<f32>(nn::util::Max<u32>(shape.height, least))};
    record::TextureDraw draw;
    draw.pSampler = &sampler;
    draw.pViewport = &area;
    draw.pScale = scale;
    draw.pPosition = engine::pZeroPosition;
    record::CopyTexture(holder, draw);
}

}  // namespace

void LayerProfiler::Begin(const char* const* ppName, u32 color) {
    if (!NN_UTIL_HAS_ANY(flags, LayerProfilerFlag::On) || state == State_Stopped) return;
    const s32 worker = engine::WorkerIndex();
    const u8 shade = shades[worker];
    shades[worker] = static_cast<u8>(1 - shade);
    LayerProfilerListener* pTold = GetListener();
    if (pTold == nullptr) return;

    const f32* pColor = s_ProfilerColors[color][shade];
    f32 shown[4] = {pColor[0], pColor[1], pColor[2], pColor[3]};
    if (sectionCount < SectionLimit) {
        const u32 index = nn::os::AtomicRef<u32>(sectionCount).fetch_add(1, nn::os::MemoryOrder_Relaxed);
        if (index < SectionLimit) {
            sections.get(static_cast<s32>(index)) = *ppName;
            if (NN_UTIL_HAS_ANY(flags, LayerProfilerFlag::Focus) && pFocus != nullptr) {
                const bool isFocus = pFocus == *ppName;
                if (isFocus) {
                    shown[0] = 1.0f;
                    shown[1] = 0.0f;
                    shown[2] = 0.0f;
                }
                shown[3] = isFocus ? 1.0f : 0.0f;
            }
        } else {
            sectionCount = SectionLimit;
        }
    }
    pTold->BeginWorkerSection(worker, ppName, shown);
}

void LayerItemCall::InvokeMethod(LayerStep& step) {
    if (pObject == nullptr || method.IsNull()) return;
    u8* const pTarget = method.GetThis(pObject);
    const engine::GuestCode code = method.GetCode(pTarget);
    if (reinterpret_cast<void*>(code) == engine::addresses.pLayer3dDrawMethod) {
        gsys::DrawLayer3D(*reinterpret_cast<Layer*>(pTarget), step);
    } else {
        CallMethod(code, pTarget, step);
    }
}

void LayerItemCall::InvokeGpuTimesItem(LayerStep& step) {
    if (pObject == nullptr || method.IsNull()) return;
    u8* const pTarget = method.GetThis(pObject);
    const engine::GuestCode code = method.GetCode(pTarget);
    if (reinterpret_cast<void*>(code) == engine::addresses.pGpuTimesItemDraw) {
        gsys::DrawGpuTimesItem(*reinterpret_cast<gsys::GpuTimesItemOwner*>(pTarget), step);
    } else if (reinterpret_cast<void*>(code) != engine::addresses.pEmptyItemMethod) {
        CallMethod(code, pTarget, step);
    }
}

void LayerDisplay::AddList(LayerList& list, Layer& layer) {
    if (!NN_UTIL_HAS_ANY(list.flags, agl::lyr::CommandListFlag::HasCommands)) return;
    list.pLayer = &layer;
    if (NN_UTIL_HAS_ANY(layer.state, LayerState::Sorted)) AddSorted(list);
}

void LayerDisplay::AddSorted(LayerList& list) {
    const s32 index = __atomic_fetch_add(&sortedCount, 1, __ATOMIC_ACQ_REL);
    if (index < sortedCapacity) ppSorted[index] = &list;
}

LayerStep LayerDisplay::MakeItemStep(DrawHolder& holder, s32 step) {
    LayerStep made;
    made.step = step;
    made.displayIndex = index;
    made.pDisplayTarget = pTarget;
    made.pTarget = &renderBuffer;
    made.priority = -1;
    made.pViewport = &viewport;
    made.flag50 = true;
    made.pHolder = &holder;
    return made;
}

void LayerDisplay::DrawItem(LayerItem* pItem, LayerStep& step) {
    if (pItem != nullptr && NN_UTIL_HAS_ANY(pItem->flags, LayerItemFlag::On)) pItem->Draw(step);
}

void LayerDisplay::DrawBegin(DrawHolder& holder) {
    LayerStep step = MakeItemStep(holder, 0);
    DrawItem(pBeginItem, step);
    LayerDisplayClear clear = clearFlags;
    if (renderBuffer.GetRenderTargetDepth() == nullptr) clear = clear & ~LayerDisplayClear::Depth;
    if (clear == LayerDisplayClear::None) return;
    RenderBufferClearValues values;
    for (auto& color : values.colors) {
        for (s32 i = 0; i < 4; ++i) color[i] = clearColor[i];
    }
    values.depth = clearDepth;
    values.stencil = clearStencil;
    const u32 targets = nn::util::ToUnderlying(clear & LayerDisplayClear::Color) |
                        (NN_UTIL_HAS_ANY(clear, LayerDisplayClear::Depth) ? 1u << kClearFlagDepthShift : 0u);
    RenderBuffer* pDrawTarget = step.GetTarget();
    record::SetUpTargets(*pDrawTarget, holder, *step.pViewport, 0, targets,
                         values);
    record::PopTarget(holder);
}

void LayerDisplay::EndList(DrawHolder& holder, s32 listIndex) {
    LayerList& list = pRecorder->End(holder, listIndex);
    if (!NN_UTIL_HAS_ANY(list.flags, agl::lyr::CommandListFlag::HasCommands)) return;
    list.pLayer = nullptr;
    AddSorted(list);
}

void LayerDisplay::RecordBeginEnd() {
    const bool isSubmitted = NN_UTIL_HAS_ANY(flags, LayerDisplayFlag::SubmitsLists);
    {
        DrawHolder holder;
        const s32 list = pRecorder->Begin(holder, {.pName = kRendererName, .sortKey = SortKey_Begin, .isSubmitted = isSubmitted});
        DrawBegin(holder);
        EndList(holder, list);
    }
    DrawHolder holder;
    const s32 list = pRecorder->Begin(holder, {.pName = kRendererName, .sortKey = SortKey_End, .isSubmitted = isSubmitted});
    LayerStep step = MakeItemStep(holder, 1);
    DrawItem(pEndItem, step);
    EndList(holder, list);
}

bool Layer::Is3D() const { return engine::HasVirtuals(this, engine::pLayer3DVirtuals); }

s32 Layer::GetStepCount() const { return Is3D() ? kLayer3DStepCount : 1; }

const char* Layer::GetStepName(s32 step) const {
    static constexpr const char* kNames[kLayer3DStepCount] = {"CalcView", "CalcGPU", "BG", "Opa(Debug)", "Opa", "Xlu", "Xlu(Debug)",
                                                              "PostEffect", "DebugInfo", "FinalImage", "Text(Debug)"};
    return Is3D() ? kNames[step] : "Layer2D";
}

bool Layer::KeepsTarget() const { return Is3D() && view != -1; }

bool Layer::IsStepSkipped(s32 step) const { return Is3D() && step == kLayer3DSkippedStep; }

bool Layer::IsStepProfiled(s32 step) const {
    if (!Is3D() || step != kLayer3DProfiledStep || !NN_UTIL_HAS_ANY(layer3DFlags, Layer3DFlag::OptionalStep2)) return false;
    return pPipeline == nullptr || NN_UTIL_HAS_ANY(pPipeline->recordFlags, gsys::PipelineRecordFlag::ProfiledStep2);
}

LayerStep Layer::MakeStep(LayerDisplay& display, DrawHolder& holder, s32 step) {
    LayerStep made;
    made.step = step;
    made.displayIndex = display.index;
    made.pDisplayTarget = display.pTarget;
    made.pTarget = &display.renderBuffer;
    made.pLayer = this;
    made.priority = priority;
    const bool usesAttachment =
        NN_UTIL_HAS_ANY(flags, LayerFlag::Unk0 | LayerFlag::Unk5) && NN_UTIL_HAS_ANY(flags, LayerFlag::AttachmentOn);
    if (usesAttachment && pAttachment != nullptr) {
        made.pCamera = pAttachment->camera;
        made.pProjection = pAttachment->pProjection;
    } else {
        made.pCamera = pCamera != nullptr ? static_cast<const void*>(pCamera) : engine::pDefaultCamera;
        made.pProjection = pProjection != nullptr ? static_cast<const void*>(pProjection) : engine::pDefaultProjection;
    }
    made.pViewport = &viewport;
    made.flag50 = (state & (LayerState::Unk15 | LayerState::Unk2)) == LayerState::Unk15;
    made.pHolder = &holder;
    return made;
}

void Layer::BeginStep(LayerStep& step) {
    if (IsStepProfiled(step.step) && s_pLayerProfiler != nullptr) {
        const char* pStepName = GetStepName(step.step);
        s_pLayerProfiler->Begin(&pStepName, kProfilerColor);
    }
    // (the engine then asks whether the step is skipped and for its name, and uses neither)
}

void Layer::EndStep(LayerStep& step) {
    // (the engine first asks whether the step is skipped, and does not use it)
    if (IsStepProfiled(step.step)) EndProfiler();
    nn::os::YieldThread();
}

void Layer::DrawStep(LayerStep& step) {
    const u32 index = static_cast<u32>(step.step);
    LayerStepItems& items = pSteps[index < stepCount ? index : 0u];
    if (!NN_UTIL_HAS_ANY(items.flags, LayerStepItemsFlag::On)) return;

    BeginStep(step);
    // (the count is read once; the engine's begin and end of an item do nothing but ask if the step is skipped)
    LayerItem** ppItems = items.ppItems;
    for (s32 i = 0, count = items.count; i < count; ++i) {
        if (NN_UTIL_HAS_ANY(ppItems[i]->flags, LayerItemFlag::On)) ppItems[i]->Draw(step);
    }
    EndStep(step);
}

void Layer::ClearTarget(LayerStep& step) {
    const u32 clear = clearFlags;
    if (clear == 0 || step.GetTarget() == nullptr || step.pDisplayTarget == nullptr) return;
    RenderBufferClearValues values;
    for (auto& color : values.colors) {
        for (s32 i = 0; i < 4; ++i) color[i] = clearColor[i];
    }
    values.depth = clearDepth;
    values.stencil = kClearStencil;
    DrawHolder* pHolder = step.pHolder;
    record::SetViewport(*step.pViewport, *pHolder, *step.GetTarget());
    record::SetUpTargets(*step.GetTarget(), *pHolder, *step.pViewport, 0,
                         (clear | clear << 6) & kClearMask, values);
    record::PopTarget(*step.pHolder);
}

void Layer::RecordSteps(LayerDisplay& display, DrawHolder& holder, s32& list, s32 sortKey, LayerDisplayFlag flagsAtStart) {
    const bool isSubmitted = NN_UTIL_HAS_ANY(display.flags, LayerDisplayFlag::SubmitsLists);
    const bool listPerStep = NN_UTIL_HAS_ANY(flagsAtStart, LayerDisplayFlag::ListPerStepOrProfiled);
    const s32 count = GetStepCount();
    for (s32 i = 0; i < count; ++i) {
        const bool isSkipped = IsStepSkipped(i);
        const bool isProfiled = IsStepProfiled(i);
        bool endsList = true;
        if (!isSkipped && (!isProfiled || !NN_UTIL_HAS_ANY(flagsAtStart, LayerDisplayFlag::ProfiledSteps))) {
            endsList = NN_UTIL_HAS_ANY(display.flags, LayerDisplayFlag::ListPerStep);
            if (listPerStep && list == kNoList) {
                // (the engine asks for the step's name here and does not use it)
                list = display.pRecorder->Begin(holder, {.pName = engine::pEmptyString,
                                                         .sortKey = sortKey + i, .isSubmitted = isSubmitted});
            }
            LayerStep step = MakeStep(display, holder, i);
            DrawStep(step);
        }
        if (!listPerStep || !endsList || list == kNoList) continue;
        display.AddList(display.pRecorder->End(holder, list), *this);
        list = kNoList;
    }
}

u32 Layer::CountDynamicTextures() const {
    const DynamicTextureAllocator* pTextures = s_pDynamicTextureAllocator;
    const u32 worker = engine::WorkerIndex();
    u64 held = 0;
    for (s32 i = 0; i < static_cast<s32>(pTextures->recordCount); ++i) {
        const DynamicTextureRecord* pRecord = pTextures->ppRecords[i];
        if (pRecord != nullptr) held += pRecord->pArenas[worker < pRecord->arenaCount ? worker : 0u].usedSize;
    }
    return static_cast<u32>(held);
}

void Layer::CheckDynamicTextures() {
    if (CountDynamicTextures() == dynamicTextureCount) return;
    CheckTextureLeaks(s_pDynamicTextureAllocator);
}

void Layer::CopyToTarget(LayerStep& step, TextureSamplerData& sampler, const Viewport& area) {
    auto& target = *step.GetTarget();
    CopyToArea(*step.pHolder, sampler, area);
    record::PopTarget(*step.pHolder);
}

void Layer::MakePauseTexture(LayerStep& step, const void* pTexture, const Viewport& area) {
    DrawHolder& holder = *step.pHolder;
    const f32 width = area.bounds.x1 - area.bounds.x0;
    const f32 height = area.bounds.y1 - area.bounds.y0;
    DynamicTextureDesc desc;
    desc.format = TextureFormat::R8_G8_B8_A8_Unorm;
    desc.width = static_cast<u32>(static_cast<s32>(width));
    desc.height = static_cast<u32>(static_cast<s32>(height));
    record::FreeTexture(pPauseTexture);
    pPauseTexture = &record::AllocateTexture(holder, desc, engine::TexturePlace::PauseTexture, false);

    record::Sampler shown(true);
    shown.Set(const_cast<void*>(pTexture));
    record::LocalColorTarget target;
    target.SetTexture(pPauseTexture);
    const ViewportBounds& bounds = step.pViewport->bounds;
    record::LocalBuffer local;
    local.SetSize({bounds.x1 - bounds.x0, bounds.y1 - bounds.y0});
    local.buffer.SetPhysicalArea(nn::util::Min(width, 0.0f), nn::util::Min(height, 0.0f), nn::util::Max(width, 0.0f), nn::util::Max(height, 0.0f));
    local.buffer.SetRenderTargetColor(0, &target.Get());
    record::BeginTargets(local.buffer, holder, 0);
    record::SetViewport(local.viewport, holder, local.buffer);
    ApplyCopyState(holder);
    CopyToArea(holder, shown.Get(), area);
    record::PopTarget(holder);
    record::SetViewport(*step.pViewport, holder, *step.GetTarget());
}

void Layer::PreDraw(LayerStep& step) {
    DrawHolder& holder = *step.pHolder;
    const auto& stepViewport = *step.pViewport;
    if (LayerProfiler* pProfiler = s_pLayerProfiler) {
        pName[nameSize - 1] = 0;
        pProfiler->Begin(&pName, kProfilerColor);
    }
    dynamicTextureCount = CountDynamicTextures();

    const auto& first = *step.GetTarget();
    const Viewport area = CalcTargetArea(stepViewport, first);
    RenderTargetColor* pFirstColor = first.GetRenderTargetColor(0);
    Layer* pOwner = hasOwnTarget != 0 && pTargetLayer == nullptr ? this : pTargetLayer;
    if (pOwner != nullptr && pOwner->hasOwnTarget != 0) step.pOwnTarget = &pOwner->ownTarget;

    if (pPauseTexture != nullptr) {
        if (NN_UTIL_HAS_ANY(targetFlags, LayerTargetFlag::FreePauseTexture)) {
            record::FreeTexture(pPauseTexture);
        } else {
            record::Sampler shown(true);
            shown.Set(pPauseTexture);
            auto& target = *step.GetTarget();
            record::SetViewport(stepViewport, holder, target);
            record::BeginTargets(target, holder, 0);
            ApplyCopyState(holder);
            CopyToTarget(step, shown.Get(), area);
        }
    }
    if (NN_UTIL_HAS_ALL(targetFlags, LayerTargetFlag::MakePauseTexture)) {
        MakePauseTexture(step, &record::GetShown(*pFirstColor), area);
    }
    if (pDither != nullptr) DrawLayerDither(pDither, holder, 0, step.GetTarget(), step.pViewport);
    if (NN_UTIL_HAS_ANY(targetFlags, LayerTargetFlag::StartTexture) && pStartTexture != nullptr) {
        ApplyCopyState(holder);
        auto& sampler = startSampler;
        sampler.Show(*static_cast<const TextureData*>(pStartTexture));
        auto& target = *step.GetTarget();
        record::SetViewport(stepViewport, holder, target);
        record::BeginTargets(target, holder, 0);
        CopyToTarget(step, sampler, area);
    }
    if (auto* pCaptured = reinterpret_cast<Capture*>(pCapture); pCaptured != nullptr && pCaptured->isOn == 1) {
        pCaptured->Begin(holder, record::GetShown(*pFirstColor));
    }
    targetFlags = targetFlags & ~LayerTargetFlag::PauseOnce;
    if (s_pLayerSystem != nullptr) {
        static_cast<sead::ProjectionRoot*>(const_cast<void*>(step.pProjection))->GetProjectionMatrix();   // (brought up to date)
    }
}

void Layer::PostDraw(LayerStep& step) {
    Layer* pOwner = hasOwnTarget != 0 && pUnk210 == nullptr ? this : pTargetLayer;
    if (pOwner != nullptr && pOwner->hasOwnTarget != 0) {
        pOwner->pTargetName[pOwner->targetNameSize - 1] = 0;
        step.pOwnTarget = nullptr;
    }
    if (pDither != nullptr) {
        RenderBuffer* pBuffer = hasOwnTarget != 0 ? &ownTarget : step.GetTarget();
        Viewport area;
        if (hasOwnTarget != 0) {
            area.bounds = CalcViewportBounds(ownTarget.GetVirtualWidth(), ownTarget.GetVirtualHeight(), agl::s_ViewportMode);
        } else {
            area = *step.pViewport;
        }
        area.vtable = record::GetViewportVirtuals();
        DrawLayerDither(pDither, *step.pHolder, 1, pBuffer, &area);
    }
    const auto* pCaptured = reinterpret_cast<const Capture*>(pCapture);
    if (pCaptured != nullptr && pCaptured->isOn == 1 && pCaptured->isReady == 1) {
        DrawLayerCapture(pCapture, *step.pHolder, step.GetTarget(), step.pViewport);
    }
    CheckDynamicTextures();
    EndProfiler();
}

void Layer::Record(LayerDisplay& display, Layer& layer, s32 sortKey) {
    DrawHolder holder;
    const LayerDisplayFlag flagsAtStart = display.flags;
    const bool isSubmitted = NN_UTIL_HAS_ANY(flagsAtStart, LayerDisplayFlag::SubmitsLists);
    s32 list = display.pRecorder->Begin(holder, {.pName = engine::pEmptyString, .sortKey = sortKey, .isSubmitted = isSubmitted});

    LayerStep before = layer.MakeStep(display, holder, LayerStep::Step_None);
    layer.PreDraw(before);
    if (!layer.KeepsTarget()) layer.ClearTarget(before);
    if (list != kNoList && NN_UTIL_HAS_ANY(display.flags, LayerDisplayFlag::ListPerStep)) {
        display.AddList(display.pRecorder->End(holder, list), layer);
        list = kNoList;
    }
    layer.RecordSteps(display, holder, list, sortKey + 1, flagsAtStart);

    if (list == kNoList && NN_UTIL_HAS_ANY(display.flags, LayerDisplayFlag::ListPerStep)) {
        list = display.pRecorder->Begin(holder, {.pName = engine::pEmptyString, .sortKey = sortKey + 1 + layer.GetStepCount(), .isSubmitted = isSubmitted});
    }
    LayerStep after = layer.MakeStep(display, holder, LayerStep::Step_None);
    if (NN_UTIL_HAS_ALL(display.flags, LayerDisplayFlag::DebugDraw)) DrawLayerDebug(&layer, &after);
    layer.PostDraw(after);
    if (list != kNoList) display.AddList(display.pRecorder->End(holder, list), layer);
}

void Layer::RecordSkippedSteps(LayerDisplay& display, Layer& layer, s32 sortKey) {
    const bool isSubmitted = NN_UTIL_HAS_ANY(display.flags, LayerDisplayFlag::SubmitsLists);
    DrawHolder holder;
    const s32 list = display.pRecorder->Begin(holder, {.pName = engine::pEmptyString, .sortKey = sortKey, .isSubmitted = isSubmitted});
    LayerStep step = layer.MakeStep(display, holder, 0);   // (one for all the steps)
    for (s32 count = layer.GetStepCount(); step.step < count; ++step.step) {
        if (layer.IsStepSkipped(step.step)) layer.DrawStep(step);
    }
    display.AddList(display.pRecorder->End(holder, list), layer);
}

void Layer::RecordProfiledSteps(LayerDisplay& display, Layer& layer, s32 sortKey) {
    const LayerDisplayFlag flagsAtStart = display.flags;
    if (!NN_UTIL_HAS_ANY(flagsAtStart, LayerDisplayFlag::ProfiledSteps)) return;
    const bool isSubmitted = NN_UTIL_HAS_ANY(flagsAtStart, LayerDisplayFlag::SubmitsLists);
    DrawHolder holder;
    s32 list = kNoList;
    for (s32 i = 0, count = layer.GetStepCount(); i < count; ++i) {
        const bool isSkipped = layer.IsStepSkipped(i);
        const bool isDrawn = layer.IsStepProfiled(i) && !isSkipped;
        bool endsList = true;
        if (isDrawn) {
            endsList = NN_UTIL_HAS_ANY(display.flags, LayerDisplayFlag::ListPerStep);
            if (list == kNoList) {
                list = display.pRecorder->Begin(holder, {.pName = engine::pEmptyString,
                                                         .sortKey = sortKey + 1 + i, .isSubmitted = isSubmitted});
            }
            LayerStep step = layer.MakeStep(display, holder, i);
            layer.DrawStep(step);
        }
        if (!endsList || list == kNoList) continue;
        display.AddList(display.pRecorder->End(holder, list), layer);
        list = kNoList;
    }
    if (list != kNoList) display.AddList(display.pRecorder->End(holder, list), layer);
}

Layer* FindLayer3D(s32 layer) {
    const LayerRenderer& layers = *s_pLayerRenderer;
    const Layer* pLayer = layers.ppLayers[static_cast<u32>(layer) < layers.layerCount ? layer : 0];
    if (pLayer == nullptr) return nullptr;
    return static_cast<Layer*>(pLayer->Cast(engine::MakeTypeObject(engine::pLayer3DType, engine::pLayer3DTypeVtable)));
}

}  // namespace agl::lyr
