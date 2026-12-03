#include "gsys/gsys_FrameRecording.h"

#include <algorithm>
#include <atomic>

#include "agl/agl_DrawHolder.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

constexpr usize kJobRun = 0x10 / 8;
constexpr s32 kSortKeyPerPriority = 0x102;
constexpr s32 kSortKeyBase = 0xffff;

/// The object the layers belong to
struct LayerRenderer {
    u8 reserved00[0xd0] = {};
    LayerJobs* pJobs = nullptr;   // +0xd0
};
static_assert(NN_OFFSETOF(LayerRenderer, pJobs) == 0xd0);

template <typename T>
T* GetObject(void* pVariable) {
    return *static_cast<T**>(pVariable);
}

s32 Take(s32& counter) { return std::atomic_ref<s32>(counter).fetch_add(1, std::memory_order_relaxed); }

/// The costliest first
void SortRenderJobs(RenderPipeline& pipeline) {
    std::stable_sort(pipeline.ppPointers, pipeline.ppPointers + pipeline.jobCount,
                     [](const RenderJobEntry* pA, const RenderJobEntry* pB) {
                         return static_cast<s32>(pA->hint) > static_cast<s32>(pB->hint);
                     });
}

void RecordRenderJobs(RenderPipeline& pipeline) {
    const engine::Calls& calls = engine::GetCalls();
    s32 index = Take(pipeline.runCounter);
    while (index < pipeline.jobCount) {
        const u32 entryIndex = static_cast<u32>(index);
        RenderJobEntry& entry = pipeline.pEntries[entryIndex < pipeline.entryLimit ? entryIndex : 0u];
        PassInlineArg arg = {};
        agl::DrawHolder holder;
        calls.render_job_record(entry.pQueue, &holder, pipeline.jobList, entry.pKey, entry.pPass, &entry.range, &arg);
        if (pipeline.pObject32f8 != nullptr) calls.render_job_report(pipeline.pObject32f8, &arg);
        index = Take(pipeline.runCounter);
        calls.yield_thread();
    }
}

void RunLayerJob(LayerJob& job) {
    const engine::Calls& calls = engine::GetCalls();
    void* pCode = engine::GetVirtual(&job, kJobRun);
    if (pCode != engine::GetAddresses().pLayerJobRun) {
        calls.layer_job_run(pCode, &job);
        return;
    }
    if (job.pLayer == nullptr && (job.kind == LayerJob::Kind::Layer || job.kind == LayerJob::Kind::Empty)) return;
    job.flags |= LayerJob::Flag_Run;
    if (job.kind == LayerJob::Kind::Display) {
        job.pDisplay->RecordBeginEnd();
        return;
    }
    const s32 priority = job.pLayer->priority;
    const s32 sortKey = priority * kSortKeyPerPriority + kSortKeyBase;
    switch (job.kind) {
    case LayerJob::Kind::Layer: agl::lyr::Layer::Record(*job.pDisplay, *job.pLayer, sortKey); break;
    case LayerJob::Kind::Compute: agl::lyr::Layer::RecordProfiledSteps(*job.pDisplay, *job.pLayer, sortKey); break;
    case LayerJob::Kind::Empty: calls.layer_list_begin_unused(job.pDisplay, job.pLayer, priority + 1); break;
    default: break;
    }
}

}  // namespace

void LayerJobs::RunFirst() {
    for (s32 i = Take(firstTaken); i < firstCount; i = Take(firstTaken)) RunLayerJob(*ppFirst[i]);
}

void LayerJobs::RunSecond() {
    for (s32 i = Take(secondTaken); i < secondCount; i = Take(secondTaken)) RunLayerJob(*ppSecond[i]);
}

void LayerJobs::Run() {
    if (worker != static_cast<s32>(engine::GetCalls().worker_index())) RunFirst();
    RunSecond();
    RunFirst();
}

void RecordFrame(u32 parts) {
    const engine::Calls& calls = engine::GetCalls();
    const engine::Addresses& addresses = engine::GetAddresses();
    auto* pManager = GetObject<RenderPipelineManager>(addresses.pPipelineManager);
    if ((parts & FramePart::SortRenderJobs) != 0 && pManager != nullptr) {
        for (s32 i = 0; i < pManager->pipelineCount; ++i) SortRenderJobs(*pManager->ppPipelines[i]);
    }
    if ((parts & FramePart::RenderJobs) != 0 && pManager != nullptr) {
        // (ours, not the game's: one thread records the longest layer while the others record the render jobs)
        if (void* pEarly = calls.take_early_layer_job(); pEarly != nullptr) {
            RunLayerJob(*static_cast<LayerJob*>(pEarly));
            calls.early_layer_job_done();
        }
        for (s32 i = 0; i < pManager->pipelineCount; ++i) RecordRenderJobs(*pManager->ppPipelines[i]);
    }
    if ((parts & FramePart::Layers) != 0) GetObject<LayerRenderer>(addresses.pLayerRenderer)->pJobs->Run();
}

}  // namespace gsys
