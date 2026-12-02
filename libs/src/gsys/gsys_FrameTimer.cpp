#include "gsys/gsys_FrameTimer.h"

#include <algorithm>
#include <iterator>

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

}  // namespace

f32 GetFrameStep(const FrameTimerGlobals& globals) {
    const FrameTimer& timer = *globals.pTimer;
    if (timer.usesCoreRecords == 0 || !IsFrameThread(*globals.pThreadSystem, *globals.pThreadRegistry)) {
        return timer.step;
    }
    const u32 core = GetCoreIndex(globals.coreSlot);
    return timer.cores[core < FrameTimer::CoreCount ? core : 0].step;
}

}  // namespace gsys
