#include "agl/agl_Layer.h"

#include <algorithm>
#include <utility>

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_RenderTarget.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Layer3D.h"
#include "gsys/gsys_RenderPipeline.h"

namespace agl::lyr {

namespace {

constexpr s32 kNoList = -1;
constexpr u32 kProfilerColor = 3;
constexpr u32 kClearMask = 1u << 0 | 1u << 8 | 1u << 16 | 1u << 24;
constexpr u32 kClearStencil = 0xff;
constexpr u32 kRenderBufferEnd = 0x28 / 8;
constexpr u32 kProfilerEnd = 8 / 8;
constexpr usize kVtableHeader = 0x10;
constexpr char kRendererName[] = "agl::lyr::Renderer";
constexpr s32 kLayer3DStepCount = 11;
constexpr s32 kLayer3DSkippedStep = 1;
constexpr s32 kLayer3DProfiledStep = 2;
constexpr u32 kClearFlagDepthShift = 8;

/// The dynamic texture allocator's parts, each with a record per worker
struct DynamicTextures {
    struct WorkerRecord {
        u8 reserved00[0x30] = {};
        s64 count = 0;                   // +0x30
        u8 reserved38[0xe8 - 0x38] = {};
    };
    static_assert(sizeof(WorkerRecord) == 0xe8);
    struct Part {
        u8 reserved00[0x48] = {};
        u32 workerCount = 0;             // +0x48
        u8 reserved4c[4] = {};
        WorkerRecord* pWorkers = nullptr; // +0x50
    };

    u8 reserved0000[0x2a48] = {};
    s32 partCount = 0;                   // +0x2a48
    u8 reserved2a4c[4] = {};
    Part** ppParts = nullptr;            // +0x2a50
};
static_assert(NN_OFFSETOF(DynamicTextures::Part, pWorkers) == 0x50);
static_assert(NN_OFFSETOF(DynamicTextures, ppParts) == 0x2a50);

struct Capture {
    u8 reserved000[0x878] = {};
    u8 isOn = 0;      // +0x878
    u8 isReady = 0;   // +0x879
};

LayerProfiler* GetProfiler() { return *static_cast<LayerProfiler**>(engine::GetAddresses().pProfiler); }

bool IsOwn(void* pCode, void* pTranslated) { return pCode == pTranslated; }

void EndProfiler() {
    LayerProfiler* pProfiler = GetProfiler();
    if (pProfiler == nullptr || (pProfiler->flags & LayerProfiler::Flag_On) == 0) return;
    if (pProfiler->state == LayerProfiler::State_Stopped) return;
    void* pListener = (pProfiler->flags & LayerProfiler::Flag_Own) != 0 ? pProfiler : pProfiler->pListener;
    if (pListener == nullptr) return;
    const engine::Calls& calls = engine::GetCalls();
    calls.profiler_end(engine::GetVirtual(pListener, kProfilerEnd), pListener, calls.worker_index());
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
        case 1:
            x = bounds.y0;
            y = (height - sumX) + bounds.x0;
            break;
        case 2:
            x = (bounds.y0 + width) - sumY;
            y = bounds.x0;
            break;
        case 3:
            x = (width - sumX) + bounds.x0;
            y = (bounds.y0 + height) - sumY;
            break;
        case 4: x = (width - sumX) + bounds.x0; break;
        case 5: y = (bounds.y0 + height) - sumY; break;
        default: break;
    }
    if (bounds.mode == 1 || bounds.mode == 2) std::swap(drawnWidth, drawnHeight);

    const f32* pPart = target.GetPhysicalArea();
    const f32 partWidth = pPart[2] - pPart[0];
    const f32 partHeight = pPart[3] - pPart[1];
    const engine::Addresses& addresses = engine::GetAddresses();
    Viewport area;
    area.vtable = reinterpret_cast<u64>(addresses.pViewportVtable) + kVtableHeader;
    area.bounds.x0 = (x * partWidth) / width + pPart[0];
    area.bounds.y0 = (y * partHeight) / height + pPart[1];
    area.bounds.x1 = (partWidth * drawnWidth) / width + area.bounds.x0;
    area.bounds.y1 = (partHeight * drawnHeight) / height + area.bounds.y0;
    area.bounds.mode = *static_cast<const s32*>(addresses.pViewportMode);
    return area;
}

void ApplyCopyState(DrawHolder& holder) {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    record::Apply(holder, state);
}

/// The whole texture on the area
void CopyToArea(DrawHolder& holder, TextureSamplerData& sampler, const Viewport& area) {
    const DynamicTextureShape& shape = sampler.shape;
    constexpr u16 k2dArray = 3;
    const u32 least = shape.type == k2dArray ? shape.height : 1u;
    const f32 scale[2] = {(area.bounds.x1 - area.bounds.x0) / static_cast<f32>(std::max<u32>(shape.width, 1)),
                          (area.bounds.y1 - area.bounds.y0) / static_cast<f32>(std::max<u32>(shape.height, least))};
    record::TextureDraw draw;
    draw.pSampler = &sampler;
    draw.pViewport = &area;
    draw.pScale = scale;
    draw.pPosition = static_cast<const f32*>(engine::GetAddresses().pBlitUnkB);
    record::CopyTexture(holder, draw);
}

}  // namespace

void LayerItem::Draw(LayerStep& step) {
    const engine::Calls& calls = engine::GetCalls();
    const engine::Addresses& addresses = engine::GetAddresses();
    void* pInvoke = pCallTable[0];
    if (pInvoke != addresses.pItemInvoke) {
        calls.layer_item_draw(pInvoke, &pCallTable, &step);
        return;
    }
    const bool isVirtual = (adjustment & 1) != 0;
    if (pObject == nullptr || (method == 0 && !isVirtual)) return;
    u8* pTarget = pObject + (adjustment >> 1);
    void* pCode = reinterpret_cast<void*>(method);
    if (isVirtual) pCode = *reinterpret_cast<void**>(*reinterpret_cast<u8**>(pTarget) + method);
    if (pCode == addresses.pItemDrawLayer3d) {
        gsys::DrawLayer3D(*reinterpret_cast<Layer*>(pTarget), step);
    } else {
        calls.layer_item_draw(pCode, pTarget, &step);
    }
}

void LayerDisplay::AddList(LayerList& list, Layer& layer) {
    if ((list.flags & LayerList::Flag_HasCommands) == 0) return;
    if (list.commandUsed > layer.largestList) layer.largestList = list.commandUsed;
    list.pLayer = &layer;
    if ((layer.flags88 & Layer::Flag88_Sorted) != 0) AddSorted(list);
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
    made.pTarget = renderBuffer;
    made.priority = -1;
    made.pViewport = viewport;
    made.flag50 = true;
    made.pHolder = &holder;
    return made;
}

void LayerDisplay::DrawItem(LayerItem* pItem, LayerStep& step) {
    if (pItem != nullptr && (pItem->flags & LayerItem::Flag_On) != 0) pItem->Draw(step);
}

void LayerDisplay::DrawBegin(DrawHolder& holder) {
    LayerStep step = MakeItemStep(holder, 0);
    DrawItem(pBeginItem, step);
    u32 clear = clearFlags;
    if (reinterpret_cast<const RenderBuffer*>(renderBuffer)->GetRenderTargetDepth() == nullptr) clear &= ~Clear_Depth;
    if (clear == 0) return;
    RenderBufferClearValues values;
    for (auto& color : values.colors) {
        for (s32 i = 0; i < 4; ++i) color[i] = clearColor[i];
    }
    values.depth = clearDepth;
    values.stencil = clearStencil;
    const u32 targets = (clear & Clear_Color) | ((clear & Clear_Depth) != 0 ? 1u << kClearFlagDepthShift : 0u);
    const engine::Calls& calls = engine::GetCalls();
    void* pDrawTarget = step.GetTarget();
    record::SetUpTargets(holder, *static_cast<RenderBuffer*>(pDrawTarget), *static_cast<const Viewport*>(step.pViewport), 0, targets,
                         values);
    calls.render_buffer_end(engine::GetVirtual(pDrawTarget, kRenderBufferEnd), pDrawTarget, &holder);
}

void LayerDisplay::EndList(DrawHolder& holder, s32 listIndex) {
    LayerList& list = pRecorder->End(holder, listIndex);
    if ((list.flags & LayerList::Flag_HasCommands) == 0) return;
    list.pLayer = nullptr;
    AddSorted(list);
}

void LayerDisplay::RecordBeginEnd() {
    const u32 kind = (flags & Flag_ListKind) != 0 ? 1u : 0u;
    {
        DrawHolder holder;
        const s32 list = pRecorder->Begin(holder, {.pName = kRendererName, .sortKey = SortKey_Begin, .kind = kind});
        DrawBegin(holder);
        EndList(holder, list);
    }
    DrawHolder holder;
    const s32 list = pRecorder->Begin(holder, {.pName = kRendererName, .sortKey = SortKey_End, .kind = kind});
    LayerStep step = MakeItemStep(holder, 1);
    DrawItem(pEndItem, step);
    EndList(holder, list);
}

bool Layer::IsBaseCode(Virtual index) const {
    return GetCode(index) == static_cast<void* const*>(engine::GetAddresses().pLayerVirtuals)[index];
}

bool Layer::IsLayer3DCode(Virtual index) const {
    return GetCode(index) == static_cast<void* const*>(engine::GetAddresses().pLayer3DVirtuals)[index];
}

s32 Layer::GetStepCount() const {
    if (IsBaseCode(Virtual_StepCount)) return 1;
    if (IsLayer3DCode(Virtual_StepCount)) return kLayer3DStepCount;
    return static_cast<s32>(engine::GetCalls().layer_step_count(GetCode(Virtual_StepCount), const_cast<Layer*>(this)));
}

bool Layer::KeepsTarget() const {
    if (IsBaseCode(Virtual_KeepsTarget)) return false;
    if (IsLayer3DCode(Virtual_KeepsTarget)) return view != -1;
    return engine::GetCalls().layer_keeps_target(GetCode(Virtual_KeepsTarget), const_cast<Layer*>(this)) & 1;
}

bool Layer::IsStepSkipped(s32 step) const {
    if (IsBaseCode(Virtual_IsStepSkipped)) return false;
    if (IsLayer3DCode(Virtual_IsStepSkipped)) return step == kLayer3DSkippedStep;
    return engine::GetCalls().layer_step_test(GetCode(Virtual_IsStepSkipped), const_cast<Layer*>(this), step) & 1;
}

bool Layer::IsStepProfiled(s32 step) const {
    if (IsBaseCode(Virtual_IsStepProfiled)) return false;
    if (IsLayer3DCode(Virtual_IsStepProfiled)) {
        if (step != kLayer3DProfiledStep || (flags8e9 & Flag8e9_OptionalStep2) == 0) return false;
        return pPipeline == nullptr || (pPipeline->jobFlags3b19 & gsys::RenderPipeline::JobFlags3b19_ProfiledStep2) != 0;
    }
    return engine::GetCalls().layer_step_test(GetCode(Virtual_IsStepProfiled), const_cast<Layer*>(this), step) & 1;
}

LayerStep Layer::MakeStep(LayerDisplay& display, DrawHolder& holder, s32 step) {
    const engine::Addresses& addresses = engine::GetAddresses();
    LayerStep made;
    made.step = step;
    made.displayIndex = display.index;
    made.pDisplayTarget = display.pTarget;
    made.pTarget = display.renderBuffer;
    made.pLayer = this;
    made.priority = priority;
    const bool usesAttachment = (flags & (Flag_Unk0 | Flag_Unk5)) != 0 && (flags & Flag_AttachmentOn) != 0;
    if (usesAttachment && pAttachment != nullptr) {
        made.pCamera = pAttachment->camera;
        made.pProjection = pAttachment->pProjection;
    } else {
        made.pCamera = pCamera != nullptr ? pCamera : addresses.pDefaultCamera;
        made.pProjection = pProjection != nullptr ? pProjection : addresses.pDefaultProjection;
    }
    made.pViewport = viewport;
    made.flag50 = (flags88 & (Flag88_Unk15 | Flag88_Unk2)) == Flag88_Unk15;
    made.pHolder = &holder;
    return made;
}

void Layer::BeginStep(LayerStep& step) {
    const engine::Calls& calls = engine::GetCalls();
    if (IsStepProfiled(step.step) && GetProfiler() != nullptr) {
        u64 name = calls.layer_step_name(GetCode(Virtual_StepName), this, step.step);
        calls.profiler_begin(GetProfiler(), &name, kProfilerColor);
    }
    // (the engine then asks whether the step is skipped and for its name, and uses neither)
}

void Layer::EndStep(LayerStep& step) {
    // (the engine first asks whether the step is skipped, and does not use it)
    if (IsStepProfiled(step.step)) EndProfiler();
    engine::GetCalls().yield_thread();
}

void Layer::DrawStep(LayerStep& step) {
    const engine::Calls& calls = engine::GetCalls();
    const engine::Addresses& addresses = engine::GetAddresses();
    const u32 index = static_cast<u32>(step.step);
    LayerStepItems& items = pSteps[index < stepCount ? index : 0u];
    if ((items.flags & LayerStepItems::Flag_On) == 0) return;

    if (IsOwn(GetCode(Virtual_BeginStep), addresses.pLayerBeginStep)) {
        BeginStep(step);
    } else {
        calls.layer_step_event(GetCode(Virtual_BeginStep), this, &step);
    }
    // (the count is read once; the engine's own begin and end of an item do nothing but ask if the step is skipped)
    LayerItem** ppItems = items.ppItems;
    for (s32 i = 0, count = items.count; i < count; ++i) {
        LayerItem& item = *ppItems[i];
        if (!IsOwn(GetCode(Virtual_BeginItem), addresses.pLayerBeginItem)) {
            calls.layer_item_event(GetCode(Virtual_BeginItem), this, &step, &item);
        }
        if ((item.flags & LayerItem::Flag_On) != 0) item.Draw(step);
        if (!IsOwn(GetCode(Virtual_EndItem), addresses.pLayerEndItem)) {
            calls.layer_item_event(GetCode(Virtual_EndItem), this, &step, &item);
        }
    }
    if (IsOwn(GetCode(Virtual_EndStep), addresses.pLayerEndStep)) {
        EndStep(step);
    } else {
        calls.layer_step_event(GetCode(Virtual_EndStep), this, &step);
    }
}

void Layer::ClearTarget(LayerStep& step) {
    const u32 clear = clearFlags;
    if (clear == 0 || step.GetTarget() == nullptr || step.pDisplayTarget == nullptr) return;
    const engine::Calls& calls = engine::GetCalls();
    RenderBufferClearValues values;
    for (auto& color : values.colors) {
        for (s32 i = 0; i < 4; ++i) color[i] = clearColor[i];
    }
    values.depth = clearDepth;
    values.stencil = kClearStencil;
    DrawHolder* pHolder = step.pHolder;
    record::SetViewport(*pHolder, *static_cast<const Viewport*>(step.pViewport), *static_cast<const RenderBuffer*>(step.GetTarget()));
    record::SetUpTargets(*pHolder, *static_cast<RenderBuffer*>(step.GetTarget()), *static_cast<const Viewport*>(step.pViewport), 0,
                         (clear | clear << 6) & kClearMask, values);
    void* pTarget = step.GetTarget();
    calls.render_buffer_end(engine::GetVirtual(pTarget, kRenderBufferEnd), pTarget, step.pHolder);
}

void Layer::RecordSteps(LayerDisplay& display, DrawHolder& holder, s32& list, s32 sortKey, u32 flagsAtStart) {
    const u32 kind = (display.flags & LayerDisplay::Flag_ListKind) != 0 ? 1u : 0u;
    const bool listPerStep = (flagsAtStart & LayerDisplay::Flag_ListPerStepOr5) != 0;
    const s32 count = GetStepCount();
    for (s32 i = 0; i < count; ++i) {
        const bool isSkipped = IsStepSkipped(i);
        const bool isProfiled = IsStepProfiled(i);
        bool endsList = true;
        if (!isSkipped && (!isProfiled || (flagsAtStart & LayerDisplay::Flag_ProfiledSteps) == 0)) {
            endsList = (display.flags & LayerDisplay::Flag_ListPerStep) != 0;
            if (listPerStep && list == kNoList) {
                // (the engine asks for the step's name here and does not use it)
                list = display.pRecorder->Begin(holder, {.pName = engine::GetAddresses().pEmptyString,
                                                         .sortKey = sortKey + i, .kind = kind});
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
    auto* pTextures = *static_cast<DynamicTextures**>(engine::GetAddresses().pDynamicTextures);
    const u32 worker = engine::GetCalls().worker_index();
    s64 held = 0;
    for (s32 i = 0; i < pTextures->partCount; ++i) {
        const DynamicTextures::Part* pPart = pTextures->ppParts[i];
        if (pPart != nullptr) held += pPart->pWorkers[worker < pPart->workerCount ? worker : 0u].count;
    }
    return static_cast<u32>(held);
}

void Layer::CheckDynamicTextures() {
    if (CountDynamicTextures() == dynamicTextureCount) return;
    engine::GetCalls().dta_check_leaks(*static_cast<DynamicTextures**>(engine::GetAddresses().pDynamicTextures));
}

void Layer::CopyToTarget(LayerStep& step, TextureSamplerData& sampler, const Viewport& area) {
    auto& target = *static_cast<RenderBuffer*>(step.GetTarget());
    CopyToArea(*step.pHolder, sampler, area);
    record::EndBuffer(*step.pHolder, target);
}

void Layer::MakePauseTexture(LayerStep& step, const void* pTexture, const Viewport& area) {
    constexpr u32 kFormat = 0x1e;
    DrawHolder& holder = *step.pHolder;
    const f32 width = area.bounds.x1 - area.bounds.x0;
    const f32 height = area.bounds.y1 - area.bounds.y0;
    DynamicTextureDesc desc;
    desc.format = kFormat;
    desc.width = static_cast<u32>(static_cast<s32>(width));
    desc.height = static_cast<u32>(static_cast<s32>(height));
    record::FreeTexture(pPauseTexture);
    pPauseTexture = &record::AllocateTexture(holder, desc, engine::TexturePlace::PauseTexture, false);

    record::Sampler shown(true);
    shown.Set(const_cast<void*>(pTexture));
    record::LocalColorTarget target;
    target.SetTexture(pPauseTexture);
    const ViewportBounds& bounds = static_cast<const Viewport*>(step.pViewport)->bounds;
    record::LocalBuffer local;
    local.SetSize({bounds.x1 - bounds.x0, bounds.y1 - bounds.y0});
    local.buffer.SetPhysicalArea(std::min(width, 0.0f), std::min(height, 0.0f), std::max(width, 0.0f), std::max(height, 0.0f));
    local.buffer.SetRenderTargetColor(0, &target.Get());
    record::BeginTargets(holder, local.buffer, 0);
    record::SetViewport(holder, local.viewport, local.buffer);
    ApplyCopyState(holder);
    CopyToArea(holder, reinterpret_cast<TextureSamplerData&>(shown.Get()), area);
    record::PopTarget(holder);
    record::SetViewport(holder, *static_cast<const Viewport*>(step.pViewport), *static_cast<RenderBuffer*>(step.GetTarget()));
}

void Layer::PreDraw(LayerStep& step) {
    const engine::Calls& calls = engine::GetCalls();
    DrawHolder& holder = *step.pHolder;
    const auto& stepViewport = *static_cast<const Viewport*>(step.pViewport);
    if (LayerProfiler* pProfiler = GetProfiler()) {
        pName[nameSize - 1] = 0;
        calls.profiler_begin(pProfiler, &pName, kProfilerColor);
    }
    dynamicTextureCount = CountDynamicTextures();

    const auto& first = *static_cast<const RenderBuffer*>(step.GetTarget());
    const Viewport area = CalcTargetArea(stepViewport, first);
    RenderTargetColor* pFirstColor = first.GetRenderTargetColor(0);
    Layer* pOwner = hasOwnTarget != 0 && pTargetLayer == nullptr ? this : pTargetLayer;
    if (pOwner != nullptr && pOwner->hasOwnTarget != 0) step.pOwnTarget = pOwner->ownTarget;

    if (pPauseTexture != nullptr) {
        if ((flags884 & Flag884_FreePauseTexture) != 0) {
            record::FreeTexture(pPauseTexture);
        } else {
            record::Sampler shown(true);
            shown.Set(pPauseTexture);
            auto& target = *static_cast<RenderBuffer*>(step.GetTarget());
            record::SetViewport(holder, stepViewport, target);
            record::BeginTargets(holder, target, 0);
            ApplyCopyState(holder);
            CopyToTarget(step, reinterpret_cast<TextureSamplerData&>(shown.Get()), area);
        }
    }
    if ((flags884 & Flag884_MakePauseTexture) == Flag884_MakePauseTexture) {
        MakePauseTexture(step, &record::GetShown(*pFirstColor), area);
    }
    if (pDither != nullptr) calls.layer_dither_draw(pDither, &holder, 0, step.GetTarget(), step.pViewport);
    if ((flags884 & Flag884_StartTexture) != 0 && pStartTexture != nullptr) {
        ApplyCopyState(holder);
        auto& sampler = reinterpret_cast<TextureSamplerData&>(startSampler);
        sampler.Show(*static_cast<const RegisteredTextureData*>(pStartTexture));
        auto& target = *static_cast<RenderBuffer*>(step.GetTarget());
        record::SetViewport(holder, stepViewport, target);
        record::BeginTargets(holder, target, 0);
        CopyToTarget(step, sampler, area);
    }
    if (const auto* pCaptured = reinterpret_cast<const Capture*>(pCapture); pCaptured != nullptr && pCaptured->isOn == 1) {
        calls.layer_capture_begin(pCapture, &holder, &record::GetShown(*pFirstColor));
    }
    flags884 &= static_cast<u16>(~Flag884_PauseOnce);
    if (*static_cast<void* const*>(engine::GetAddresses().pLayerSystem) != nullptr) {
        calls.projection_matrix(const_cast<void*>(step.pProjection));   // (brought up to date)
    }
    if (!IsBaseCode(Virtual_StartTarget)) calls.layer_step_event(GetCode(Virtual_StartTarget), this, &step);
}

void Layer::PostDraw(LayerStep& step) {
    const engine::Calls& calls = engine::GetCalls();
    const engine::Addresses& addresses = engine::GetAddresses();
    if (!IsBaseCode(Virtual_FinishTarget)) calls.layer_step_event(GetCode(Virtual_FinishTarget), this, &step);
    Layer* pOwner = hasOwnTarget != 0 && pUnk210 == nullptr ? this : pTargetLayer;
    if (pOwner != nullptr && pOwner->hasOwnTarget != 0) {
        pOwner->pTargetName[pOwner->targetNameSize - 1] = 0;
        step.pOwnTarget = nullptr;
    }
    if (pDither != nullptr) {
        void* pBuffer = hasOwnTarget != 0 ? ownTarget : step.GetTarget();
        Viewport area;
        if (hasOwnTarget != 0) {
            area.bounds = CalcViewportBounds(ownTargetSize[0], ownTargetSize[1], *static_cast<s32*>(addresses.pViewportMode));
        } else {
            area = *static_cast<const Viewport*>(step.pViewport);
        }
        area.vtable = reinterpret_cast<u64>(addresses.pViewportVtable) + kVtableHeader;
        calls.layer_dither_draw(pDither, step.pHolder, 1, pBuffer, &area);
    }
    const auto* pCaptured = reinterpret_cast<const Capture*>(pCapture);
    if (pCaptured != nullptr && pCaptured->isOn == 1 && pCaptured->isReady == 1) {
        calls.layer_capture_draw(pCapture, step.pHolder, step.GetTarget(), step.pViewport);
    }
    CheckDynamicTextures();
    EndProfiler();
}

void Layer::Record(LayerDisplay& display, Layer& layer, s32 sortKey) {
    const engine::Calls& calls = engine::GetCalls();
    const engine::Addresses& addresses = engine::GetAddresses();
    DrawHolder holder;
    const u32 flagsAtStart = display.flags;
    const u32 kind = (flagsAtStart & LayerDisplay::Flag_ListKind) != 0 ? 1u : 0u;
    s32 list = display.pRecorder->Begin(holder, {.pName = addresses.pEmptyString, .sortKey = sortKey, .kind = kind});

    LayerStep before = layer.MakeStep(display, holder, LayerStep::Step_None);
    calls.layer_step_event(layer.GetCode(Virtual_PreDraw), &layer, &before);
    if (!layer.KeepsTarget()) layer.ClearTarget(before);
    if (list != kNoList && (display.flags & LayerDisplay::Flag_ListPerStep) != 0) {
        display.AddList(display.pRecorder->End(holder, list), layer);
        list = kNoList;
    }
    layer.RecordSteps(display, holder, list, sortKey + 1, flagsAtStart);

    if (list == kNoList && (display.flags & LayerDisplay::Flag_ListPerStep) != 0) {
        list = display.pRecorder->Begin(holder, {.pName = addresses.pEmptyString, .sortKey = sortKey + 1 + layer.GetStepCount(), .kind = kind});
    }
    LayerStep after = layer.MakeStep(display, holder, LayerStep::Step_None);
    if ((display.flags & LayerDisplay::Flag_DebugDraw) == LayerDisplay::Flag_DebugDraw) calls.layer_debug_draw(&layer, &after);
    if (IsOwn(layer.GetCode(Virtual_PostDraw), addresses.pLayerPostDraw)) {
        layer.PostDraw(after);
    } else {
        calls.layer_step_event(layer.GetCode(Virtual_PostDraw), &layer, &after);
    }
    if (list != kNoList) display.AddList(display.pRecorder->End(holder, list), layer);
}

void Layer::RecordSkippedSteps(LayerDisplay& display, Layer& layer, s32 sortKey) {
    const u32 kind = (display.flags & LayerDisplay::Flag_ListKind) != 0 ? 1u : 0u;
    DrawHolder holder;
    const s32 list = display.pRecorder->Begin(holder, {.pName = engine::GetAddresses().pEmptyString, .sortKey = sortKey, .kind = kind});
    LayerStep step = layer.MakeStep(display, holder, 0);   // (one for all the steps)
    for (s32 count = layer.GetStepCount(); step.step < count; ++step.step) {
        if (layer.IsStepSkipped(step.step)) layer.DrawStep(step);
    }
    display.AddList(display.pRecorder->End(holder, list), layer);
}

void Layer::RecordProfiledSteps(LayerDisplay& display, Layer& layer, s32 sortKey) {
    const u32 flagsAtStart = display.flags;
    if ((flagsAtStart & LayerDisplay::Flag_ProfiledSteps) == 0) return;
    const u32 kind = (flagsAtStart & LayerDisplay::Flag_ListKind) != 0 ? 1u : 0u;
    DrawHolder holder;
    s32 list = kNoList;
    for (s32 i = 0, count = layer.GetStepCount(); i < count; ++i) {
        const bool isSkipped = layer.IsStepSkipped(i);
        const bool isDrawn = layer.IsStepProfiled(i) && !isSkipped;
        bool endsList = true;
        if (isDrawn) {
            endsList = (display.flags & LayerDisplay::Flag_ListPerStep) != 0;
            if (list == kNoList) {
                list = display.pRecorder->Begin(holder, {.pName = engine::GetAddresses().pEmptyString,
                                                         .sortKey = sortKey + 1 + i, .kind = kind});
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

}  // namespace agl::lyr
