#include "gsys/gsys_FrameRecording.h"

#include "gsys/gsys_GameLayer3D.h"
#include <algorithm>

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderJob.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SystemTask.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Thread.h"

namespace gsys {

namespace {

constexpr s32 kSortKeyPerPriority = 0x102;
constexpr s32 kSortKeyBase = 0xffff;

template <typename T>
T* GetObject(void* pVariable) {
    return *static_cast<T**>(pVariable);
}

s32 Take(s32& counter) { return nn::os::AtomicRef<s32>(counter).fetch_add(1, nn::os::MemoryOrder_Relaxed); }

/// The costliest first
void SortRenderJobs(RenderPipeline& pipeline) {
    std::stable_sort(pipeline.ppPointers, pipeline.ppPointers + pipeline.jobCount,
                     [](const RenderJobEntry* pA, const RenderJobEntry* pB) {
                         return static_cast<s32>(pA->hint) > static_cast<s32>(pB->hint);
                     });
}

void RecordRenderJobs(RenderPipeline& pipeline) {
    s32 index = Take(pipeline.runCounter);
    while (index < pipeline.jobCount) {
        const u32 entryIndex = static_cast<u32>(index);
        RenderJobEntry& entry = pipeline.pEntries[entryIndex < pipeline.entryLimit ? entryIndex : 0u];
        PassInlineArg arg = {};
        agl::DrawHolder holder;
        RecordRenderJob(*entry.pQueue, holder, *pipeline.pJobRecorder, *entry.pKey,
                        *static_cast<JobPass*>(const_cast<void*>(entry.pPass)), {entry.range.start, entry.range.count}, &arg);
        if (pipeline.pObject32f8 != nullptr) ReportRenderJob(pipeline.pObject32f8, &arg);
        index = Take(pipeline.runCounter);
        nn::os::YieldThread();
    }
}

void RunLayerJob(LayerJob& job) {
    if (!job.IsLayerJob()) engine::Fatal("a layer's job of an unknown class");   // DEVIATION(engine-classes-known-only)
    job.Run();
}

}  // namespace

void LayerJob::Run() {
    if (pLayer == nullptr && (kind == Kind::Layer || kind == Kind::SkippedSteps)) return;
    flags |= Flag_Run;
    if (kind == Kind::Display) {
        pDisplay->RecordBeginEnd();
        return;
    }
    const s32 priority = pLayer->priority;
    const s32 sortKey = priority * kSortKeyPerPriority + kSortKeyBase;
    switch (kind) {
    case Kind::Layer: agl::lyr::Layer::Record(*pDisplay, *pLayer, sortKey); break;
    case Kind::ProfiledSteps: agl::lyr::Layer::RecordProfiledSteps(*pDisplay, *pLayer, sortKey); break;
    case Kind::SkippedSteps: agl::lyr::Layer::RecordSkippedSteps(*pDisplay, *pLayer, priority + 1); break;
    default: break;
    }
}

void SystemSettings::RunFirstLayerJobs() {
    for (s32 i = Take(firstLayersTaken); i < firstLayerCount; i = Take(firstLayersTaken)) RunLayerJob(*ppFirstLayers[i]);
}

void SystemSettings::RunSecondLayerJobs() {
    for (s32 i = Take(secondLayersTaken); i < secondLayerCount; i = Take(secondLayersTaken)) RunLayerJob(*ppSecondLayers[i]);
}

void SystemSettings::RunLayerJobs() {
    if (lateLayerWorker != static_cast<s32>(engine::WorkerIndex())) RunFirstLayerJobs();
    RunSecondLayerJobs();
    RunFirstLayerJobs();
}

void RecordFrame(u32 parts) {
    RenderPipelineManager* pManager = s_pPipelineManager;
    if ((parts & FramePart::SortRenderJobs) != 0 && pManager != nullptr) {
        for (s32 i = 0; i < pManager->pipelineCount; ++i) SortRenderJobs(*pManager->ppPipelines[i]);
    }
    if ((parts & FramePart::RenderJobs) != 0 && pManager != nullptr) {
        for (s32 i = 0; i < pManager->pipelineCount; ++i) RecordRenderJobs(*pManager->ppPipelines[i]);
    }
    if ((parts & FramePart::Layers) != 0) s_pSystemTask->pSettings->RunLayerJobs();
}

}  // namespace gsys
