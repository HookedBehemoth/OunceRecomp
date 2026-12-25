// gsys's singletons made at boot (SystemTask::Prepare): each one's createInstance, which makes it on the heap when there
// is none, and the set-ups that are memory from the heap and little else. What a constructor leaves unwritten (padding, an
// NVN object) is left so here
#include "gsys/gsys_SystemTask.h"

#include <cstdio>
#include <cstring>
#include <new>

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_Layer.h"
#include "agl/agl_LayerList.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Resource.h"
#include "engine/engine_System.h"
#include "gsys/gsys_Arena.h"
#include "gsys/gsys_DynamicResolution.h"
#include "gsys/gsys_FrameRecording.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ModelResource.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SystemPrograms.h"
#include "gsys/gsys_ViewCreate.h"
#include "sead/sead_Heap.h"
#include "sead/sead_Singleton.h"

namespace engine::res {
__attribute__((weak)) extern const char s_EmptyPath[];
}

namespace agl::lyr {
SEAD_SINGLETON_IMAGE(LayerSystem);
SEAD_SINGLETON_IMAGE(LayerProfiler);
}  // namespace agl::lyr

namespace gsys {

SEAD_SINGLETON_IMAGE(GpuTimes);
SEAD_SINGLETON_IMAGE(Singleton84ea2830);
SEAD_SINGLETON_IMAGE(MinimumPrograms);
SEAD_SINGLETON_IMAGE(SystemPrograms);
SEAD_SINGLETON_IMAGE(Arenas);
SEAD_SINGLETON_IMAGE(SceneViewLayout);
SEAD_SINGLETON_IMAGE(PictureSettings);
SEAD_SINGLETON_IMAGE(BinaryCheckModel);
SEAD_SINGLETON_IMAGE(PipelineManager);
__attribute__((weak)) extern const unsigned char s_DynamicResolutionVirtuals[];
__attribute__((weak)) extern const unsigned char s_GroupRecordsVirtuals[];
__attribute__((weak)) extern const unsigned char s_ModelTextureUserVirtuals[];
__attribute__((weak)) extern const unsigned char s_SystemSettingsVirtuals[];
__attribute__((weak)) extern const unsigned char s_FrameJobVirtuals[];

// The dynamic resolution's actions' tables, a class each
__attribute__((weak)) extern const unsigned char s_GpuTimeResolutionVirtuals[];
__attribute__((weak)) extern const unsigned char s_GpuTimeValueActionVirtuals[];
__attribute__((weak)) extern const unsigned char s_GpuTimeFeatureActionVirtuals[];

namespace {

constexpr s32 kAlignment = 8;

/// Elements in memory of the heap (null: the thread's), null when it is full, not constructed
template <typename T>
T* AllocElements(sead::Heap* pHeap, s32 count) {
    return static_cast<T*>(agl::detail::AllocHeapMemory(pHeap, sizeof(T) * static_cast<u64>(count), kAlignment));
}

template <s32 N>
void ConstructString(sead::FixedSafeString<N>& string) {
    ::new (static_cast<void*>(&string)) sead::FixedSafeString<N>();
    string.terminate();
}

/// A set of reports for a frame of the GPU's times
GpuTimestampFrame* MakeTimestampFrame(sead::Heap* pHeap) {
    void* const pMemory = agl::detail::AllocHeapMemory(pHeap, sizeof(GpuTimestampFrame), kAlignment);
    std::memset(pMemory, 0, sizeof(GpuTimestampFrame));
    auto* const pFrame = static_cast<GpuTimestampFrame*>(pMemory);
    pFrame->set.Construct();
    pFrame->reported = TimestampsReported::None;
    pFrame->set.Create(1, pHeap);
    pFrame->set.Clear(0);
    return pFrame;
}

void SetUpGpuTime(GpuTime& time, sead::Heap* pHeap) {
    constexpr s32 kSampleCount = 20;
    time.micros = 0.0f;
    time.time = 0.0f;
    if (GpuTime::Sample* const pSamples = AllocElements<GpuTime::Sample>(pHeap, kSampleCount)) {
        time.pSamples = pSamples;
        time.capacity = kSampleCount;
    }
    time.position = 0;
    time.sampleCount = 0;
}

void SetVirtuals(GpuTimeAction& action, const unsigned char* pVirtuals) {
    *reinterpret_cast<const void**>(&action) = pVirtuals;
}

/// A frame's state as its constructor leaves it (the records' other bytes left as they were)
void ConstructFrame(DynamicResolutionFrame& frame) {
    frame.actionCount = 0;
    frame.ppActions = nullptr;
    SetVirtuals(frame.resolution, s_GpuTimeResolutionVirtuals);
    frame.resolution.ratio = 1.0f;
    frame.resolution.ratioMin = 0.8f;
    frame.resolution.scaleDown = 0.2f;
    frame.resolution.gainDown = 1.0f;
    frame.resolution.scaleUp = 0.2f;
    frame.resolution.gainUp = 1.0f;
    SetVirtuals(frame.valueAction, s_GpuTimeValueActionVirtuals);
    frame.value = 1.0f;
    frame.valueCostMin = 5.0f;
    frame.valueCost = 5.0f;
    frame.reserved054 = 0.1f;
    SetVirtuals(frame.featureAction, s_GpuTimeFeatureActionVirtuals);
    frame.isFeatureOff = 0;
    frame.featureCostMin = 15.0f;
    frame.featureCost = 20.0f;
    frame.state = 0;
    frame.nextState = 0;
    frame.step = 0;
    frame.history = 0;
    for (DynamicResolutionFrame::Record& record : frame.records) record.flags = 0;
}

}  // namespace

// f_81136560
void DynamicResolution::Initialize(sead::Heap* pHeap) {
    constexpr s32 kFrameCount = 2;
    constexpr s32 kActionCount = 3;
    constexpr f32 kBudget = 92.0f;
    flags = DynamicResolutionFlag::Made;
    flags1d = DynamicResolutionFlag1d::DeadZone;
    reserved1e[0] = reserved1e[1] = 0;
    actionMask |= (1u << kActionCount) - 1;
    if (DynamicResolutionFrame* const pNewFrames = AllocElements<DynamicResolutionFrame>(pHeap, kFrameCount)) {
        for (s32 i = 0; i < kFrameCount; ++i) ConstructFrame(pNewFrames[i]);
        pFrames = pNewFrames;
        frameCount = kFrameCount;
    }
    for (s32 i = 0; i < frameCount; ++i) {
        DynamicResolutionFrame& frame = pFrames[i];
        frame.time = 0.0f;
        frame.timeBefore = 0.0f;
        frame.lastTime = 0.0f;
        frame.state = 0;
        frame.nextState = 0;
        frame.step = 0;
        frame.history = 0;
        if (GpuTimeAction** const ppNew = AllocElements<GpuTimeAction*>(pHeap, kActionCount)) {
            frame.actionCount = kActionCount;
            frame.ppActions = ppNew;
        }
        // (in the order of the actions' bits)
        frame.ppActions[0] = &frame.resolution;
        frame.ppActions[1] = &frame.valueAction;
        frame.ppActions[2] = &frame.featureAction;
        frame.recordIndex = 0;
        for (DynamicResolutionFrame::Record& record : frame.records) {
            record.flags = 0;
            record.time = 0;
        }
    }
    budget = kBudget;
}

// f_80d31e90
void RenderPipelineManager::Construct() {
    constexpr u32 kFlags = 0x3f;
    pVirtuals = s_PipelineManagerVirtuals;
    flags = kFlags;
    allPipelines.setBuffer(0, nullptr);
    newPipelines.setBuffer(0, nullptr);
    pipelineCount = 0;
    for (u8& byte : reserved034) byte = 0;
    ppPipelines = nullptr;
    pMaterialListener = nullptr;
    for (u8& byte : reserved048) byte = 0;
    pInstanceListener = nullptr;
    dynamicResolution.pVirtuals = s_DynamicResolutionVirtuals;
    dynamicResolution.frameCount = 0;
    dynamicResolution.pFrames = nullptr;
    dynamicResolution.currentFrame = 0;
    dynamicResolution.flags = DynamicResolutionFlag::None;
    dynamicResolution.flags1d = DynamicResolutionFlag1d::None;
    dynamicResolution.reserved1e[0] = dynamicResolution.reserved1e[1] = 0;
    dynamicResolution.actionMask = 0;
    dynamicResolution.budget = 92.0f;
    dynamicResolution.deadZone = 2.0f;
    dynamicResolution.costMargin = 2.0f;
    reserved088[0] = 2.0f;
    reserved088[1] = 0.03f;
    reserved088[2] = 0.05f;
    nextGroupId = 0;
    instanceSerial = 0;
    nn::os::InitializeMutex(&pipelinesMutex, true, 0);
    nn::os::InitializeMutex(&groupsMutex, true, 0);
    groups.init(NN_OFFSETOF(ModelGroup, managerNode));
    endedGroups.init(NN_OFFSETOF(ModelGroup, sublistNode));
    endingGroups.init(NN_OFFSETOF(ModelGroup, sublistNode));
    pEndList = nullptr;
    pGroupRecordsVirtuals = s_GroupRecordsVirtuals;
    groupRecords.setBuffer(0, nullptr);
    nn::os::InitializeMutex(&deletionsMutex, true, 0);
    deletions.setBuffer(0, nullptr);
    freeDeletions.setBuffer(0, nullptr);
    queuedDeletions.setBuffer(0, nullptr);
    reserved198 = 100.0f;
    groupOrder = 1;
    groupFilter = 0;
    groupSerial = 0;
    textureUser.delegate = {s_ModelTextureUserVirtuals, this, engine::addresses.pModelTextureChanged, 0};
    reserved1c8 = 0;
    singleSteps = PipelineSingleStep::None;
    reserved1d4 = 0;
    resolutionDone = 0;
    frameStarted = 0;
    frameDone = 0;
    reserved1e4 = 0;
    viewsDone = 0;
    reserved1ec = 0;
    viewsBegun = 0;
    biasStarted = 0;
    biasDone = 0;
    groupSortStarted = 0;
    groupSortDone = 0;
    reserved204 = 0;
    visibleHeadsDone = 0;
    setupStarted = 0;
    setupDone = 0;
    reserved214 = 0;
    gatherDone = 0;
    reserved21c = 0;
    stepsDone = 0;
    reserved224 = 0;
    reserved228 = 0;
    changeCountdown = 0;
}

// gsys_system_settings_construct
void SystemSettings::Construct() {
    constexpr JobSlot kNoJob = {nullptr, -1, 0, {}};
    const auto clear = [&kNoJob](JobSlot& slot) {
        slot.pJob = kNoJob.pJob;
        slot.thread = kNoJob.thread;
        slot.isRecording = kNoJob.isRecording;
    };
    pVirtuals = s_SystemSettingsVirtuals;
    flags = SystemSettingsFlag::TellsPhases | SystemSettingsFlag::ListsOwnJobs;
    pWorkers = nullptr;
    pPhaseListener = nullptr;
    for (auto& phase : threadJobs) {
        for (JobSlot& slot : phase) clear(slot);
    }
    for (auto& phase : endJobs) {
        for (JobSlot& slot : phase) clear(slot);
    }
    queue.Construct();
    lateLayerWorker = -1;
    firstLayersTaken = 0;
    secondLayersTaken = 0;
    for (u8& byte : reserved4e4) byte = 0;
    firstLayerCount = firstLayerCapacity = 0;
    ppFirstLayers = nullptr;
    secondLayerCount = secondLayerCapacity = 0;
    ppSecondLayers = nullptr;
    thirdLayerCount = thirdLayerCapacity = 0;
    ppThirdLayers = nullptr;
}

// gsys_system_settings_init
void SystemSettings::Initialize(sead::Heap* pHeap) {
    constexpr s32 kFirstLayerCapacity = 5;
    constexpr s32 kListsPerLayer = 3;
    constexpr s32 kQueueCapacity = PhaseCount * ThreadCount;
    constexpr s32 kRecordingPhase = 6;
    // The parts a phase's jobs do: the first thread's, and the others'
    constexpr u32 kFirstPhaseParts[ThreadCount] = {1u << 0 | 1u << 1, 1u << 2, 0, 0, 0, 0};
    struct PhaseParts {
        u32 first;
        u32 others;
    };
    constexpr PhaseParts kParts[PhaseCount] = {
        {},   // (kFirstPhaseParts)
        {1u << 3, 1u << 3},
        {1u << 4 | 1u << 5, 1u << 5},
        {1u << 6 | 1u << 7, 1u << 6},
        {1u << 8, 1u << 8},
        {FramePart::RenderJobs, FramePart::RenderJobs},
        {1u << 11 | FramePart::Layers, 1u << 11 | FramePart::Layers},
        {1u << 12 | 1u << 13 | 1u << 14, 1u << 12 | 1u << 13},
    };
    constexpr u32 kPhaseBegin = 1u << 16;
    constexpr u32 kPhaseEnd = 1u << 17;
    constexpr s32 kSortPhase = 4;   // its end sorts the render jobs

    // The layers' lists, on the thread's current heap
    const auto allocList = [](s32& capacity, LayerJob**& ppJobs, s32& count, s32 newCapacity) {
        if (newCapacity < 1) return;
        if (LayerJob** const ppNew = AllocElements<LayerJob*>(nullptr, newCapacity)) {
            ppJobs = ppNew;
            count = 0;
            capacity = newCapacity;
        }
    };
    const s32 layerCount = static_cast<s32>(agl::lyr::s_pLayerRenderer->layerCount);
    allocList(firstLayerCapacity, ppFirstLayers, firstLayerCount, kFirstLayerCapacity);
    allocList(secondLayerCapacity, ppSecondLayers, secondLayerCount, layerCount * kListsPerLayer);
    allocList(thirdLayerCapacity, ppThirdLayers, thirdLayerCount, layerCount);

    queue.Initialize(kQueueCapacity, pHeap);
    queue.Clear();
    queue.SetGranularity(1);

    const auto makeJob = [pHeap](u32 parts) {
        auto* const pJob = AllocElements<FrameJob>(pHeap, 1);
        pJob->pVirtuals = s_FrameJobVirtuals;
        pJob->pName = engine::res::s_EmptyPath;
        pJob->parts = parts;
        return pJob;
    };
    for (s32 phase = 0; phase < PhaseCount; ++phase) {
        endJobs[phase][0].pJob = makeJob(kPhaseBegin);
        endJobs[phase][1].pJob = makeJob(phase == kSortPhase ? kPhaseEnd | FramePart::SortRenderJobs : kPhaseEnd);
    }
    for (s32 phase = 0; phase < PhaseCount; ++phase) {
        for (s32 thread = 0; thread < ThreadCount; ++thread) {
            JobSlot& slot = threadJobs[phase][thread];
            slot.pJob = makeJob(phase == 0 ? kFirstPhaseParts[thread] : thread == 0 ? kParts[phase].first : kParts[phase].others);
            if (phase == kRecordingPhase) slot.isRecording = 1;
        }
    }
}

// gsys_arenas_reset
void Arenas::Reset(bool split) {
    constexpr u32 kSplitAlignment = 0x40;
    const u32 size = split ? memorySize / Count & ~(kSplitAlignment - 1) : memorySize;
    s64 most = 0;
    s64 total = 0;
    for (s32 i = 0; i < Count; ++i) {
        Arena& arena = arenas[i];
        const s64 used = static_cast<s32>(static_cast<u32>(arena.cursor) - static_cast<u32>(arena.start));
        // (the engine compares them as unsigned)
        if (static_cast<u64>(most) < static_cast<u64>(used)) most = used;
        total += used;
        arena.size = size;
        arena.start = reinterpret_cast<u64>(pMemory) + (split ? static_cast<u64>(size) * i : 0);
        arena.cursor = arena.start;
    }
    if (mostUsed <= static_cast<u64>(most)) mostUsed = static_cast<u32>(most);
    if (totalUsed <= static_cast<u64>(total)) totalUsed = static_cast<u32>(total);
}

namespace detail {

void CreateGpuTimes(sead::Heap* pHeap) {
    if (engine::pGpuTimes != nullptr) return;
    auto* const pTimes = static_cast<GpuTimes*>(
        sead::NewSingleton(pHeap, sizeof(GpuTimes), s_GpuTimesDisposerVirtuals, s_pGpuTimesDisposer));
    pTimes->pVirtuals = s_GpuTimesVirtuals;
    for (GpuTime& time : pTimes->times) {
        time.pSamples = nullptr;
        time.capacity = 0;
        time.position = 0;
        time.sampleCount = 0;
    }
    pTimes->flags = GpuTimesFlag::None;
    pTimes->frameCount = 1;
    pTimes->currentFrame = 0;
    pTimes->reserved70[0] = 95.0f;
    pTimes->reserved70[1] = 2.0f;
    pTimes->reserved70[2] = 0.03f;
    pTimes->reserved70[3] = 0.05f;
    engine::pGpuTimes = pTimes;
}

void InitializeGpuTimes(GpuTimes* pTimes, sead::Heap* pHeap) {
    pTimes->flags = GpuTimesFlag::On;
    pTimes->pRead = MakeTimestampFrame(pHeap);
    pTimes->pRecord = MakeTimestampFrame(pHeap);
    pTimes->pSpare = MakeTimestampFrame(pHeap);
    for (GpuTime& time : pTimes->times) SetUpGpuTime(time, pHeap);
}

void CreateSingleton84ea2830(sead::Heap* pHeap) {
    if (s_pSingleton84ea2830 != nullptr) return;
    auto* const pSystem = static_cast<Singleton84ea2830*>(
        sead::NewSingleton(pHeap, sizeof(Singleton84ea2830), s_Singleton84ea2830DisposerVirtuals, s_pSingleton84ea2830Disposer));
    pSystem->pVirtuals = s_Singleton84ea2830Virtuals;
    s_pSingleton84ea2830 = pSystem;
}

void CreateSystemPrograms(sead::Heap* pHeap) {
    if (s_pSystemPrograms != nullptr) return;
    auto* const pPrograms = static_cast<SystemPrograms*>(
        sead::NewSingleton(pHeap, sizeof(SystemPrograms), s_SystemProgramsDisposerVirtuals, s_pSystemProgramsDisposer));
    pPrograms->pVirtuals = s_SystemProgramsVirtuals;
    pPrograms->archive.Construct();
    s_pSystemPrograms = pPrograms;
}

void CreateMinimumPrograms(sead::Heap* pHeap) {
    if (s_pMinimumPrograms != nullptr) return;
    auto* const pPrograms = static_cast<MinimumPrograms*>(sead::NewSingleton(
        pHeap, sizeof(MinimumPrograms), s_MinimumProgramsDisposerVirtuals, s_pMinimumProgramsDisposer));
    pPrograms->pVirtuals = s_MinimumProgramsVirtuals;
    pPrograms->pPrograms = nullptr;
    pPrograms->pArchive = nullptr;
    s_pMinimumPrograms = pPrograms;
}

void CreateArenas(sead::Heap* pHeap) {
    if (s_pArenaSlots != nullptr) return;
    auto* const pArenas = static_cast<Arenas*>(
        sead::NewSingleton(pHeap, sizeof(Arenas), s_ArenasDisposerVirtuals, s_pArenasDisposer));
    pArenas->pVirtuals = s_ArenasVirtuals;
    for (Arenas::Arena& arena : pArenas->arenas) arena = {};
    pArenas->pMemory = nullptr;
    pArenas->memorySize = 0;
    pArenas->mostUsed = 0;
    pArenas->totalUsed = 0;
    s_pArenaSlots = reinterpret_cast<ArenaSlot*>(pArenas);
}

void CreateSceneViewLayout(sead::Heap* pHeap) {
    if (s_pSceneViewLayout != nullptr) return;
    auto* const pLayout = static_cast<SceneViewLayout*>(sead::NewSingleton(
        pHeap, sizeof(SceneViewLayout), s_SceneViewLayoutDisposerVirtuals, s_pSceneViewLayoutDisposer));
    pLayout->pVirtuals = s_SceneViewLayoutVirtuals;
    pLayout->viewBlock.ConstructOfGame();
    pLayout->shapeBlock.ConstructOfGame();
    ::new (static_cast<void*>(&pLayout->measureList)) agl::lyr::OwnControlList();
    pLayout->textureIds = {};
    // (the engine fills a static matrix here, from clip space to texture coordinates, that nothing else reads)
    s_pSceneViewLayout = pLayout;
}

void CreatePictureSettings(sead::Heap* pHeap) {
    if (s_pPictureSettings != nullptr) return;
    auto* const pSettings = static_cast<PictureSettings*>(sead::NewSingleton(
        pHeap, sizeof(PictureSettings), s_PictureSettingsDisposerVirtuals, s_pPictureSettingsDisposer));
    pSettings->Construct();
    s_pPictureSettings = pSettings;
}

void InitializePictureSettings(PictureSettings* pSettings, const PictureSettingsArg* pArg) {
    pSettings->pDebugHeap = static_cast<sead::Heap*>(pArg->pContext->pDebugHeap);
    for (PictureSettings::NameFilter& filter : pSettings->nameFilters) {
        filter.isChanged = 0;
        filter.name.clear();
    }
    pSettings->reservede8 = 0;
    // (with a size in the argument, the models' own memory pools here: SystemTask::Prepare, the only caller, asks for
    // none, gfx_system_init has them made)
}

void CreateBinaryCheckModel(sead::Heap* pHeap) {
    if (s_pBinaryCheckModel != nullptr) return;
    auto* const pPreview = static_cast<BinaryCheckModel*>(sead::NewSingleton(
        pHeap, sizeof(BinaryCheckModel), s_BinaryCheckModelDisposerVirtuals, s_pBinaryCheckModelDisposer));
    pPreview->pVirtuals = s_BinaryCheckModelVirtuals;
    pPreview->pPipeline = nullptr;
    pPreview->isOn = 0;
    pPreview->pChoiceNames[0] = "0:off";
    pPreview->pChoiceNames[1] = "1:on";
    pPreview->reserved810 = 0;
    pPreview->reserved818 = nullptr;
    pPreview->items.init(8);
    pPreview->pNewResource = nullptr;
    pPreview->pGroup = nullptr;
    s_pBinaryCheckModel = pPreview;
}

void CreatePipelineManager(sead::Heap* pHeap) {
    if (s_pPipelineManager != nullptr) return;
    auto* const pManager = static_cast<RenderPipelineManager*>(sead::NewSingleton(
        pHeap, sizeof(RenderPipelineManager), s_PipelineManagerDisposerVirtuals, s_pPipelineManagerDisposer));
    pManager->Construct();
    s_pPipelineManager = pManager;
}

void InitializePipelineManager(RenderPipelineManager* pManager, const SetupAllocContext* pContext) {
    constexpr s32 kMaxPipelines = 8;
    constexpr s32 kMaxGroupRecords = 0x800;
    constexpr s32 kMaxDeletions = 0x400;
    auto* const pHeap = static_cast<sead::Heap*>(pContext->pAllocator);
    auto* const pDebugHeap = static_cast<sead::Heap*>(pContext->pDebugHeap);
    pManager->allPipelines.allocBuffer(kMaxPipelines, pHeap, kAlignment);
    pManager->newPipelines.allocBuffer(kMaxPipelines, pHeap, kAlignment);
    reinterpret_cast<sead::PtrArray<RenderPipeline>*>(&pManager->pipelineCount)->allocBuffer(kMaxPipelines, pHeap, kAlignment);
    pManager->dynamicResolution.Initialize(pHeap);

    // (the deletions' memory from the debug heap, without one from the thread's current heap)
    if (pDebugHeap != nullptr) pManager->groupRecords.allocBuffer(kMaxGroupRecords, pDebugHeap, kAlignment);
    using Deletion = RenderPipelineManager::Deletion;
    if (Deletion* const pDeletions = AllocElements<Deletion>(pDebugHeap, kMaxDeletions)) {
        pManager->deletions.setBuffer(kMaxDeletions, pDeletions);
    }
    const s32 count = pManager->deletions.size();
    pManager->freeDeletions.allocBuffer(count, pDebugHeap, kAlignment);
    pManager->queuedDeletions.allocBuffer(count, pDebugHeap, kAlignment);
    for (s32 i = 0; i < count; ++i) pManager->freeDeletions.pushBack(&pManager->deletions[i]);
}

void CreateLayerSystem(sead::Heap* pHeap) {
    using namespace agl::lyr;
    if (s_pLayerSystem != nullptr) return;
    auto* const pSystem = static_cast<LayerSystem*>(
        sead::NewSingleton(pHeap, sizeof(LayerSystem), s_LayerSystemDisposerVirtuals, s_pLayerSystemDisposer));
    pSystem->pVirtuals = s_LayerSystemVirtuals;
    s_pLayerSystem = pSystem;
}

void CreateLayerProfiler(sead::Heap* pHeap) {
    using namespace agl::lyr;
    if (s_pLayerProfiler != nullptr) return;
    auto* const pProfiler = static_cast<LayerProfiler*>(
        sead::NewSingleton(pHeap, sizeof(LayerProfiler), s_LayerProfilerDisposerVirtuals, s_pLayerProfilerDisposer));
    pProfiler->pVirtuals = s_LayerProfilerVirtuals;
    pProfiler->sections.setBuffer(0, nullptr);
    pProfiler->lastSections.setBuffer(0, nullptr);
    pProfiler->sectionCount = 0;
    pProfiler->lastSectionCount = 0;
    pProfiler->pFocus = nullptr;
    pProfiler->state = 0;
    pProfiler->pListener = reinterpret_cast<LayerProfilerListener*>(pProfiler);
    pProfiler->flags = LayerProfilerFlag::On;
    s_pLayerProfiler = pProfiler;
}

void InitializeLayerProfiler(agl::lyr::LayerProfiler* pProfiler, sead::Heap* pHeap, sead::Heap* pDebugHeap, bool perCore) {
    using agl::lyr::LayerProfiler;
    constexpr s32 kMaxSections = 0x4000;
    LayerProfiler& profiler = *pProfiler;
    if (pDebugHeap == nullptr) profiler.state = LayerProfiler::State_Stopped;

    for (LayerProfiler::Log*& pLog : profiler.pLogs) pLog = nullptr;
    if (profiler.state == LayerProfiler::State_Stopped) {
        // (one without a room for the sections)
        profiler.pLogs[0] = static_cast<LayerProfiler::Log*>(::operator new(sizeof(LayerProfiler::Log), pHeap, kAlignment));
        profiler.pLogs[0]->pName = engine::res::s_EmptyPath;
    } else if (perCore && profiler.state == 0) {
        for (s32 i = 0; i < LayerProfiler::LogCount; ++i) {
            char name[0x100];
            const usize nameSize = static_cast<usize>(std::snprintf(name, sizeof(name), "GSys(%d)", i)) + 1;
            void* const pMemory = ::operator new(sizeof(LayerProfiler::LongLog) + nameSize, pDebugHeap, kAlignment);
            auto* const pLog = static_cast<LayerProfiler::LongLog*>(pMemory);
            std::memcpy(pLog + 1, name, nameSize);
            pLog->pName = engine::res::s_EmptyPath;
            profiler.pLogs[i] = reinterpret_cast<LayerProfiler::Log*>(pLog);
        }
    }

    profiler.sectionCount = 0;
    profiler.lastSectionCount = 0;
    if (profiler.state == 0) {
        for (sead::Buffer<const char*>* pNames : {&profiler.sections, &profiler.lastSections}) {
            if (const char** const ppNew = AllocElements<const char*>(pDebugHeap, kMaxSections)) pNames->setBuffer(kMaxSections, ppNew);
        }
    }
    for (u8& shade : profiler.shades) shade = 0;
}

}  // namespace detail

// f_80d31c60
void PictureSettings::Construct() {
    constexpr s32 kResourceNode = 0x290;   // (ModelResource's list node)
    pVirtuals = s_PictureSettingsVirtuals;
    changes = 0;
    options = PictureSettingsOption::Made;
    listChoices = 0;
    listOrder = 1;
    nextResourceId = 0;
    resources.init(kResourceNode);
    newResources.init(kResourceNode);
    listDelay = 0;
    listChanges = PictureSettingsListChange::Order;
    nn::os::InitializeMutex(&mutex, true, 0);
    pDebugHeap = nullptr;
    pMemoryHeap = nullptr;
    memories.setBuffer(0, nullptr);
    reserved90 = 0;
    reserved98 = 0;
    reserveda0[0] = reserveda0[1] = 0;
    antiAliasing = 0;
    nn::os::InitializeMutex(&reservedb8, true, 0);
    reservedd8 = 0;
    reservede0 = 0;
    reservede8 = 0;
    reservedec = 0;
    reservedf0 = 0;
    nn::os::InitializeMutex(&reservedf8, true, 0);
    reserved118 = 0;
    for (u64& value : reserved120) value = 0;
    reserved138.Construct(engine::pGpuMemBlockVirtuals, nullptr);
    for (NameFilter& filter : nameFilters) ConstructString(filter.name);
    minCount = 1;
    distances[0] = 0.0f;
    distances[1] = 15.0f;
    listValue = 0;
}

}  // namespace gsys
