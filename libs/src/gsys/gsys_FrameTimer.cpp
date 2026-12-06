#include "gsys/gsys_FrameTimer.h"

#include <algorithm>
#include <iterator>

#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

/// Whether the calling thread is the main thread or a job thread
bool IsFrameThread(const ThreadSystem& system, const ThreadRegistry& registry) {
    if (system.pJobThreads == nullptr) return false;
    const auto* pThread = reinterpret_cast<const ThreadObject*>(nn::os::GetTlsValue(registry.threadSlot));
    if (pThread == nullptr || pThread->kind != ThreadObject::Kind_Unk10) return false;
    if (pThread->id == system.mainThreadId) return true;
    const JobThreadIds& jobs = *system.pJobThreads;
    return std::find(std::begin(jobs.coreThreadIds), std::end(jobs.coreThreadIds), pThread->id) !=
               std::end(jobs.coreThreadIds) ||
           pThread->id == jobs.extraThreadId;
}

/// The calling thread's own record, null: it reads the timer's
const FrameTimer::CoreRecord* GetCoreRecord() {
    const FrameTimer& timer = *static_cast<const FrameTimer*>(hr_pFrameTimer);
    if (timer.usesCoreRecords == 0 || !IsFrameThread(*s_pThreadSystem, *s_pThreadRegistry)) {
        return nullptr;
    }
    const u32 core = GetCoreIndex(s_CoreIndexSlot);
    return &timer.cores[core < FrameTimer::CoreCount ? core : 0];
}

}  // namespace

f32 GetFrameStep() {
    const FrameTimer::CoreRecord* pRecord = GetCoreRecord();
    return pRecord != nullptr ? pRecord->step : static_cast<const FrameTimer*>(hr_pFrameTimer)->step;
}

f32 GetFrameUnk08() {
    const FrameTimer::CoreRecord* pRecord = GetCoreRecord();
    return pRecord != nullptr ? pRecord->unk08 : static_cast<const FrameTimer*>(hr_pFrameTimer)->unk08;
}

}  // namespace gsys
