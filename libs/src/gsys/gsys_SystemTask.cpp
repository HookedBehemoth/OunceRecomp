// gsys's system task's prepare (dta_pool_config_read): the graphics systems made at boot, in the game's order
#include "gsys/gsys_SystemTask.h"

#include <cstring>

#include "agl/agl_DisplayFrame.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_Layer.h"
#include "agl/agl_SystemInit.h"
#include "agl/agl_TextureTexels.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_Arena.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_ViewCreate.h"
#include "sead/sead_Framework.h"
#include "sead/sead_Heap.h"

namespace gsys {

namespace {

constexpr char kDrawFilter[] = "Filter = designer";
constexpr u64 kPrivateHeapSize = 0x800000;
constexpr s32 kAlignment = 8;
constexpr s32 kArenaAlignment = 0x40;
constexpr s32 kFrameBufferMethod = 3;   // the window's (getMethodFrameBuffer's 2 to 4)
constexpr s32 kRendererCount4b4 = 10;
constexpr usize kQueuesFramework = 0x258;   // the render manager's driver queues' framework (the manager's +0x280)

/// sead::ControllerMgr's controllers, as its instance holds them
struct ControllerArray {
    u8 reserved000[0x178];
    u32 count;          // +0x178
    u8 reserved17c[4];
    void** ppItems;     // +0x180
};
static_assert(NN_OFFSETOF(ControllerArray, ppItems) == 0x180);

}  // namespace

void SystemTask::Prepare() {
    sead::Heap* const pHeap = pHeaps[primaryHeap];

    // agl's systems, from its set-up arguments filled from the task's
    agl::InitArg arg;
    arg.Construct();
    {
        // (sead's BufferedSafeString::copy: cut to the buffer)
        const s32 length = (arg.drawFilter.size < static_cast<s32>(sizeof(kDrawFilter)) ? arg.drawFilter.size
                                                                                         : static_cast<s32>(sizeof(kDrawFilter))) -
                           1;
        std::memcpy(arg.drawFilter.pTop, kDrawFilter, length);
        arg.drawFilter.pTop[length] = '\0';
    }
    // (the render targets' pool, textureMemorySizes[0], sized for the output first: the host's patch at this place in the
    // game's code)
    engine::ScaleRenderTargetPool(this);
    arg.pHeap = pSetupHeap;
    arg.workHeapSize = workHeapSize;
    arg.frameHeapSize = frameHeapSize;
    arg.pDebugHeap = pDebugHeap;
    arg.privateHeapSize = kPrivateHeapSize;
    arg.textureCount = textureCount;
    arg.textureMemorySizes[0] = textureMemorySizes[0];
    arg.textureMemorySizes[1] = textureMemorySizes[1];
    arg.uniformRingSize = uniformRingSize;
    arg.uniformRingBlockCount = uniformRingBlockCount;
    arg.dynamicBlockSize = dynamicBlockSize;
    arg.dynamicBlockCount = dynamicBlockCount;
    for (s32 i = 0; i < 4; ++i) arg.queryPoolCounts[i] = queryPoolCounts[i];
    arg.minPoolSize = minPoolSize;
    arg.hostPcEnabled = nn::util::ToUnderlying(hostPc & SystemTaskHostPc::Enabled);
    arg.fromSystemTask = 1;
    std::memcpy(&arg.renderManager, &renderManager, NN_OFFSETOF(agl::RenderManagerArg, reservedcc));
    if (arg.pHeap == nullptr) arg.pHeap = sead::GetCurrentHeap();
    arg.pHeap->GetFreeSize();
    agl::InitializeSystems(arg);

    s_UnitScale = unitScale;
    auto* const pRenderManager = static_cast<agl::RenderManager*>(hr_pRenderManager);
    *reinterpret_cast<void**>(&pRenderManager->jobs[kQueuesFramework]) = pTaskMgr->pFramework;

    // The layer renderer, its arguments in the same place on the stack
    sead::Heap* const pTaskHeap = pHeap != nullptr ? pHeap : sead::GetCurrentHeap();
    pTaskHeap->GetFreeSize();
    agl::lyr::LayerRenderer::InitArg rendererArg;
    rendererArg.pVirtuals = engine::pLayerRendererArgVtable;
    rendererArg.commandSize = layerCommandSize;
    rendererArg.controlSize = layerControlSize;
    for (s32 i = 0; i < rendererArg.displayCount; ++i) {
        rendererArg.DisplaySize(i) = {displayConfig.displaySizes[i].width, displayConfig.displaySizes[i].height};
        rendererArg.VirtualSize(i) = {displayConfig.virtualSizes[i].width, displayConfig.virtualSizes[i].height};
    }
    rendererArg.listCount = layerListCount;
    rendererArg.copyCount = 2;
    // (the frame as the window's owner: sead's run-time cast, its type object made at its first use)
    sead::Framework* const pFramework = pTaskMgr->pFramework;
    auto* const pFrame = static_cast<agl::DisplayFrame*>(
        pFramework != nullptr
            ? pFramework->Cast(engine::MakeTypeObject(engine::pWindowOwnerType, engine::pWindowOwnerTypeVtable))
            : nullptr);
    rendererArg.pDisplayBuffers[0] = pFrame->GetMethodFrameBuffer(kFrameBufferMethod);
    rendererArg.pDisplayBuffers[1] = &secondDisplayBuffer;
    pFrame->submitter.function = static_cast<engine::GuestCode>(reinterpret_cast<uintptr_t>(engine::addresses.pFrameSubmit));
    pFrame->submitter.pVtable = engine::pFrameSubmitDelegateVtable;
    agl::lyr::LayerRenderer* const pRenderer = detail::CreateLayerRenderer(pTaskHeap);
    pRenderer->Initialize(rendererArg, pTaskHeap, pDebugHeap);
    pRenderer->recordsLists = 1;
    using agl::lyr::LayerRendererFlag;
    if (nn::util::HasAny(pRenderer->flags, LayerRendererFlag::Bit5)) {
        pRenderer->flags = (pRenderer->flags & ~(LayerRendererFlag::Bit4 | LayerRendererFlag::Bit5)) | LayerRendererFlag::Bit4;
    }
    pRenderer->count4b4 = kRendererCount4b4;
    if (controllerIndex != -1) {
        const auto& controllers = *reinterpret_cast<const ControllerArray*>(engine::pControllerMgr);
        pRenderer->pController = static_cast<u32>(controllerIndex) < controllers.count ? controllers.ppItems[controllerIndex] : nullptr;
    }

    // The "Perf" item, each display's first and last: the GPU's times (perf_item_draw on the task)
    auto* const pItem = static_cast<agl::lyr::LayerItem*>(agl::detail::AllocHeapMemory(pTaskHeap, sizeof(agl::lyr::LayerItem), kAlignment));
    sead::ConstructDisposer(reinterpret_cast<sead::IDisposer*>(pItem), nullptr, 0);
    pItem->call.method.function = reinterpret_cast<uintptr_t>(engine::addresses.pGpuTimesItemDraw);
    pItem->call.method.adjustment = 0;
    pItem->call.pVirtuals = engine::pPerfItemDelegateVtable;
    pItem->call.pObject = reinterpret_cast<u8*>(this);
    pItem->pVirtuals = engine::pLayerItemVtable;
    *reinterpret_cast<u32*>(&pItem->flags) = agl::lyr::LayerItem::Flag_On;
    pItem->pName = "Perf";
    pItem->count = 1;
    for (u32 i = 0; i < pRenderer->displayCount; ++i) {
        pRenderer->GetDisplay(i).pBeginItem = pItem;
        pRenderer->GetDisplay(i).pEndItem = pItem;
    }

    // The settings and the display's
    auto* const pNewSettings = static_cast<SystemSettings*>(agl::detail::AllocHeapMemory(pHeap, sizeof(SystemSettings), kAlignment));
    pNewSettings->Construct();
    pSettings = pNewSettings;
    pNewSettings->Initialize(pHeaps[primaryHeap]);
    pSettings->taskSetting619 = setting619;
    pSettings->flags &= ~SystemSettingsFlag::Bit6;
    auto* const pNewDisplay = static_cast<DisplaySettings*>(agl::detail::AllocHeapMemory(pHeap, sizeof(DisplaySettings), kAlignment));
    detail::ConstructDisplaySettings(pNewDisplay);
    pDisplaySettings = pNewDisplay;
    detail::InitializeDisplaySettings(pNewDisplay, &displayConfig, pTaskMgr->pFramework, pHeap, pDebugHeap);

    detail::CreateGpuTimes(pHeap);
    detail::InitializeGpuTimes(engine::pGpuTimes, pHeap);
    detail::CreateSingleton28(nullptr);

    // The scene's singletons
    if (nn::util::HasAny(flags, SystemTaskFlag::SceneSystems)) {
        SetupAllocContext context;
        context.pVtable = engine::pSetupAllocContextVtable;
        sead::Heap* const pContextHeap = pHeap != nullptr ? pHeap : sead::GetCurrentHeap();
        context.pAllocator = pContextHeap;
        context.pGpuHeap = pContextHeap;
        context.pDebugHeap = pDebugHeap;
        if (context.pDebugHeap == nullptr && agl::s_pScratchHeap != nullptr) context.pDebugHeap = agl::s_pScratchHeap->pDebugHeap;
        sead::Heap* const pSceneHeap = pHeap != nullptr ? pHeap : sead::GetCurrentHeap();
        pSceneHeap->GetFreeSize();
        detail::CreateSingleton38(pSceneHeap);
        const u32 size = arenaSize;
        pArenaMemory = agl::detail::AllocHeapMemory(pSceneHeap, size, kArenaAlignment);
        detail::CreateArenas(pSceneHeap);
        auto& arenas = *reinterpret_cast<Arenas*>(s_pArenaSlots);
        arenas.memorySize = size;
        arenas.pMemory = pArenaMemory;
        for (Arenas::Arena& arena : arenas.arenas) arena.limit = size;
        arenas.Reset(false);
        detail::CreateSceneViewLayout(pSceneHeap);
        detail::InitializeSceneViewLayout(const_cast<SceneViewLayout*>(s_pSceneViewLayout), &context);
        const detail::PictureSettingsArg pictureArg = {&context, 0};
        detail::CreatePictureSettings(pSceneHeap);
        detail::InitializePictureSettings(static_cast<ModelResourceList*>(hr_pPictureSettings), &pictureArg);
        detail::CreatePipelineManager(pSceneHeap);
        detail::InitializePipelineManager(s_pPipelineManager, &context);
        detail::CreateSystemPrograms(pSceneHeap);
    }
    detail::CreateLayerSystem(pHeap);
    if (nn::util::HasAny(flags, SystemTaskFlag::SceneSystems)) detail::CreateSwitchSet(pHeap);
    sead::Heap* const pProfilerDebugHeap = pDebugHeap;
    detail::CreateLayerProfiler(pHeap);
    detail::InitializeLayerProfiler(static_cast<agl::lyr::LayerProfiler*>(hr_pProfiler), pHeap, pProfilerDebugHeap,
                                    nn::util::HasAny(flags, SystemTaskFlag::ProfilerOption));
    AdjustHeaps();
}

}  // namespace gsys
