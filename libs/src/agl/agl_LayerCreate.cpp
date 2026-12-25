// agl::lyr's layer renderer and its displays made at boot (gsys::SystemTask::Prepare)
#include <cfloat>
#include <new>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_GraphicsSettings.h"
#include "agl/agl_Layer.h"
#include "agl/agl_TextureSampling.h"
#include "agl/agl_WindowBlit.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_FrameRecording.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Heap.h"
#include "sead/sead_Singleton.h"

namespace engine::res {
__attribute__((weak)) extern const char s_EmptyPath[];
}

namespace agl::lyr {

SEAD_SINGLETON_IMAGE(LayerRenderer);
__attribute__((weak)) extern const unsigned char s_LayerDisplayVirtuals[];
__attribute__((weak)) extern const unsigned char s_LayerJobVirtuals[];
__attribute__((weak)) extern const unsigned char s_WindowBlitVirtuals[];

namespace {

constexpr s32 kAlignment = 8;

/// Elements in memory of the heap (null: the thread's), null when it is full, not constructed
template <typename T>
T* AllocElements(sead::Heap* pHeap, s32 count) {
    return count < 1 ? nullptr : static_cast<T*>(detail::AllocHeapMemory(pHeap, sizeof(T) * static_cast<u64>(count), kAlignment));
}

/// Memory for the jobs, each of no layer (f_80c533b0)
void AllocJobs(sead::Buffer<gsys::LayerJob>& jobs, s32 count, sead::Heap* pHeap) {
    auto* const pNew = AllocElements<gsys::LayerJob>(pHeap, count);
    if (pNew == nullptr) return;
    for (s32 i = 0; i < count; ++i) {
        auto* const pJob = ::new (static_cast<void*>(&pNew[i])) gsys::LayerJob();
        pJob->pVtable = s_LayerJobVirtuals;
        pJob->pName = engine::res::s_EmptyPath;
    }
    jobs.setBuffer(count, pNew);
}

void ConstructTexture(TextureData& texture) {
    ::new (static_cast<void*>(&texture)) TextureData();
    texture.maxLevels = 1;
}

void ConstructColorTarget(RenderTargetDepth& target) {
    target.Initialize(engine::pColorTargetVirtuals + kVirtualTableHeader, 0, 0);
}

/// No targets, of the size 1 x 1, no table yet
void ConstructBuffer(RenderBuffer& buffer) {
    ::new (static_cast<void*>(&buffer)) RenderBuffer();
    buffer.SetVirtualSize(1.0f, 1.0f);
    buffer.SetPhysicalArea(0.0f, 0.0f, 1.0f, 1.0f);
}

}  // namespace

// f_80ec7b30
void LayerDisplay::Construct() {
    constexpr u16 kBrightness = 300;
    // (bits 0 and 2 have no name yet; the game sets ListPerStep first and takes it back)
    constexpr auto kFlags = static_cast<LayerDisplayFlag>(1u << 0 | 1u << 2) | LayerDisplayFlag::CallTogether | LayerDisplayFlag::SubmitBefore;
    pVirtuals = s_LayerDisplayVirtuals;
    index = 0;
    pTarget = nullptr;
    ConstructBuffer(renderBuffer);
    renderBuffer.SetVtable(engine::pRenderBufferVtable + 2);
    for (u8& byte : reserved080) byte = 0;
    ConstructTexture(ownColorTexture);
    ConstructTexture(ownDepthTexture);
    ConstructColorTarget(ownColorTarget);
    ownDepthTarget.Initialize(engine::pDepthTargetVirtuals + kVirtualTableHeader, 0, 0);
    ConstructColorTarget(blitSource);
    auto& blitBuffer = reinterpret_cast<RenderBuffer&>(windowBlit);
    ConstructBuffer(blitBuffer);
    blitBuffer.SetVtable(s_WindowBlitVirtuals);
    auto& blit = reinterpret_cast<WindowBlit&>(windowBlit);
    blit.mode = WindowBlitMode::None;
    blit.isFlipped = 0;
    blit.brightness = kBrightness;
    blit.debugKind = 0;
    pReserved598[0] = pReserved598[1] = nullptr;
    ConstructTexture(blitTexture);
    ConstructColorTarget(blitTarget);
    screenSize[0] = screenSize[1] = 0.0f;
    size[0] = size[1] = 0;
    virtualSize[0] = virtualSize[1] = 0;
    reserved788 = 0;
    virtualScale[0] = virtualScale[1] = 1.0f;
    pRecorder = nullptr;
    pTargetBuffer = nullptr;
    viewport.vtable = reinterpret_cast<u64>(engine::pViewportVtable) + kVirtualTableHeader;
    viewport.bounds = {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX, s_ViewportMode, 0.0f, 1.0f};
    flags = kFlags;
    layers.setBuffer(0, nullptr);
    endJobs.setBuffer(0, nullptr);
    clearFlags = LayerDisplayClear::Color | LayerDisplayClear::Depth;
    clearColor[0] = clearColor[1] = 0.3f;
    clearColor[2] = 1.0f;
    clearColor[3] = 0.0f;
    clearDepth = 1.0f;
    clearStencil = 0;
    reserved814[0] = 0;
    pReserved818[0] = pReserved818[1] = nullptr;
    sortedCount = 0;
    sortedCapacity = 0;
    ppSorted = nullptr;
    calledLimit = 0;
    pCalled = nullptr;
    calledCount = 0;
    calledCapacity = 0;
    ppCalled = nullptr;
    pBeginItem = nullptr;
    pEndItem = nullptr;
    FormatFilterIcon();
}

// f_80c53550 (which also formats the display's name, for nothing)
void LayerDisplay::Initialize(s32 newIndex, const s32 (&newSize)[2], const s32 (&newVirtualSize)[2], sead::FrameBuffer* pBuffer,
                              s32 layerCount, s32 jobCount, sead::Heap* pHeap) {
    constexpr s32 kOwnLists = 8;
    index = static_cast<u8>(newIndex);
    pTargetBuffer = pBuffer;
    layers.allocBuffer(layerCount, pHeap, kAlignment);
    AllocJobs(endJobs, 1, pHeap);
    if (const s32 count = jobCount * layerCount + kOwnLists; LayerList** const ppNew = AllocElements<LayerList*>(pHeap, count)) {
        ppSorted = ppNew;
        sortedCount = 0;
        sortedCapacity = count;
    }
    if (LayerList* const pNew = AllocElements<LayerList>(pHeap, sortedCapacity)) {
        for (s32 i = 0; i < sortedCapacity; ++i) ::new (static_cast<void*>(&pNew[i])) LayerList();
        calledLimit = static_cast<u32>(sortedCapacity);
        pCalled = pNew;
    }
    if (const s32 count = static_cast<s32>(calledLimit); LayerList** const ppNew = AllocElements<LayerList*>(pHeap, count)) {
        ppCalled = ppNew;
        calledCount = 0;
        calledCapacity = count;
    }
    auto& buffer = reinterpret_cast<RenderBuffer&>(*pTargetBuffer);
    buffer.SetPhysicalArea(0.0f, 0.0f, 0.0f, 0.0f);
    buffer.SetVirtualSize(0.0f, 0.0f);
    SetSize({static_cast<f32>(newSize[0]), static_cast<f32>(newSize[1])}, newVirtualSize);
    size[0] = newSize[0];
    size[1] = newSize[1];
    reinterpret_cast<WindowBlit&>(windowBlit).pSource = reinterpret_cast<RenderTargetColor*>(&blitSource);
    gsys::LayerJob& job = endJobs[0];
    job.kind = gsys::LayerJob::Kind::Display;
    job.pLayer = nullptr;
    job.pName = "Layer(Begin-End)";
}

void LayerDisplay::SetSize(const f32 (&newSize)[2], const s32 (&newVirtualSize)[2]) {
    using nn::util::Max;
    using nn::util::Min;
    auto& buffer = reinterpret_cast<RenderBuffer&>(*pTargetBuffer);
    const auto& area = buffer.GetPhysicalArea();
    if (newSize[0] != area[2] - area[0] || newSize[1] != area[3] - area[1]) {
        buffer.SetPhysicalArea(Min(newSize[0], 0.0f), Min(newSize[1], 0.0f), Max(newSize[0], 0.0f), Max(newSize[1], 0.0f));
        screenSize[0] = newSize[0];
        screenSize[1] = newSize[1];
        flags = flags | LayerDisplayFlag::Resized;
    }
    const f32 width = static_cast<f32>(newVirtualSize[0]);
    const f32 height = static_cast<f32>(newVirtualSize[1]);
    if (buffer.GetVirtualWidth() != width || buffer.GetVirtualHeight() != height) {
        const bool hasSize = buffer.GetVirtualWidth() * buffer.GetVirtualHeight() > 0.0f;
        virtualScale[0] = hasSize ? width / buffer.GetVirtualWidth() : 1.0f;
        virtualScale[1] = hasSize ? height / buffer.GetVirtualHeight() : 1.0f;
        virtualSize[0] = newVirtualSize[0];
        virtualSize[1] = newVirtualSize[1];
        flags = flags | LayerDisplayFlag::VirtualResized;
        buffer.SetVirtualSize(width, height);
    }
    // (a mode past sead's leaves the viewport as it is)
    if (const sead::DeviceRotation mode = viewport.bounds.mode; static_cast<u32>(mode) <= static_cast<u32>(sead::DeviceRotation::kFlipY)) {
        const ViewportBounds bounds = CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), mode);
        viewport.bounds.x0 = bounds.x0;
        viewport.bounds.y0 = bounds.y0;
        viewport.bounds.x1 = bounds.x1;
        viewport.bounds.y1 = bounds.y1;
    }
    renderBuffer.SetVirtualSize(buffer.GetVirtualWidth(), buffer.GetVirtualHeight());
    renderBuffer.SetPhysicalArea(area[0], area[1], area[2], area[3]);
}

// f_81028490
void LayerRenderer::Construct() {
    constexpr auto kFlags = static_cast<LayerRendererFlag>(0x83e);   // (Draw, Bit4, Bit5, and bits without a name)
    constexpr u8 kUpdateParts = 15;
    pVirtuals = s_LayerRendererVirtuals;
    option8 = 0;
    displayCount = 0;
    ppDisplays = nullptr;
    layerCount = 0;
    ppLayers = nullptr;
    drawJobs.setBuffer(0, nullptr);
    subDrawJobs.setBuffer(0, nullptr);
    gpuCalcJobs.setBuffer(0, nullptr);
    recorder.Construct();
    colorFormat = TextureFormat::R8_G8_B8_A8_Unorm;
    for (u8& byte : reserved1b9) byte = 0;
    depthFormat = TextureFormat::D32_Float;
    for (u8& byte : reserved1bd) byte = 0;
    for (u8& format : formats) format = 0;
    for (u8& format : lastFormats) format = 0;
    flags = kFlags;
    recordsLists = 0;
    updateParts = kUpdateParts;
    jobCount = 0;
    for (sead::JobQueue& queue : queues) queue.Construct();
    frameJobs.setBuffer(0, nullptr);
    frameGpuCalcJobs.setBuffer(0, nullptr);
    reserved4b0 = 0;
    count4b4 = 0;
    count4b8 = 0;
    nn::os::InitializeMutex(&mutex, true, 0);
    stepRequest = 0;
    stepCount = 0;
    pController = nullptr;
    lastStepRequest = 0;
    reserved4f4 = 1.0f;
    reserved4f8 = 0;
    stepFlags = 0;
    frame = 0;
    frameInterval = 1;
    turnsLists = 1;
    option504 = 0;
    option505 = 1;
}

// agl_layer_renderer_init
void LayerRenderer::Initialize(const InitArg& arg, sead::Heap* pHeap, sead::Heap* pDebugHeap) {
    constexpr s32 kListsPerLayer = 3;
    constexpr s32 kOwnJobs = 2;   // of a queue, beside the layers'
    constexpr u32 kOptionNoBit15 = 1u << 1;
    jobCount = static_cast<u8>(arg.jobCount);
    if (Layer** const ppNew = AllocElements<Layer*>(pHeap, arg.layerCount)) {
        layerCount = static_cast<u32>(arg.layerCount);
        ppLayers = ppNew;
    }
    const s32 count = static_cast<s32>(layerCount);
    AllocJobs(drawJobs, count, pHeap);
    AllocJobs(subDrawJobs, count, pHeap);
    AllocJobs(gpuCalcJobs, count, pHeap);
    frameJobs.allocBuffer(count * kListsPerLayer, pHeap, kAlignment);
    frameGpuCalcJobs.allocBuffer(count, pHeap, kAlignment);
    if (arg.copyCount != 0) {
        constexpr u32 kReserved18 = 6;   // (no reader left)
        recorder.Initialize({{static_cast<s64>(arg.commandSize), arg.controlSize}, arg.listCount, arg.copyCount, kReserved18}, pHeap, pDebugHeap);
    }
    option8 = arg.renderer08;

    if (LayerDisplay** const ppNew = AllocElements<LayerDisplay*>(pHeap, arg.displayCount)) {
        displayCount = static_cast<u32>(arg.displayCount);
        ppDisplays = ppNew;
    }
    flags = (flags & ~LayerRendererFlag::Bit15) | LayerRendererFlag::Bit4 |
            ((arg.options & kOptionNoBit15) != 0 ? LayerRendererFlag::None : LayerRendererFlag::Bit15);
    for (s32 i = 0; i < static_cast<s32>(displayCount); ++i) {
        // (sead's SafeArray: past the end, the first)
        const s32 k = i < InitArg::MaxDisplays ? i : 0;
        const InitArg::Size& shown = arg.displaySizes[k];
        const InitArg::Size& drawn = arg.virtualSizes[k];
        auto* const pDisplay = AllocElements<LayerDisplay>(pHeap, 1);
        pDisplay->Construct();
        ppDisplays[i] = pDisplay;
        pDisplay->Initialize(i, {shown.width, shown.height}, {drawn.width, drawn.height}, arg.pDisplayBuffers[k], count, jobCount, pHeap);
        if (arg.commandSize != 0) pDisplay->pRecorder = &recorder;
    }
    for (s32 i = 0; i < count; ++i) ppLayers[i] = nullptr;

    reserved1e0[0] = reserved1e0[1] = 0;
    for (sead::JobQueue& queue : queues) {
        const bool isGpuCalc = &queue == &queues[3];
        queue.Initialize(isGpuCalc ? count : count + kOwnJobs, pHeap);
        queue.Clear();
    }
    FormatFilterIcon();
}

LayerRenderer* CreateLayerRenderer(sead::Heap* pHeap) {
    if (s_pLayerRenderer != nullptr) return s_pLayerRenderer;
    auto* const pRenderer = static_cast<LayerRenderer*>(
        sead::NewSingleton(pHeap, sizeof(LayerRenderer), s_LayerRendererDisposerVirtuals, s_pLayerRendererDisposer));
    pRenderer->Construct();
    s_pLayerRenderer = pRenderer;
    return pRenderer;
}

}  // namespace agl::lyr
