#include "gsys/gsys_FrameTimer.h"

#include <algorithm>
#include <iterator>

#include "engine/engine_Calls.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/os/os_Atomic.h"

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
    const FrameTimer& timer = *s_pFrameTimer;
    if (timer.coreGroups == 0 || !IsFrameThread(*s_pThreadSystem, *s_pThreadRegistry)) return nullptr;
    const u32 core = GetCoreIndex(s_CoreIndexSlot);
    return &timer.cores[core < FrameTimer::CoreCount ? core : 0];
}

void SetCoreStep(FrameTimer& timer, FrameTimer::CoreRecord& record, u32 core, u32 group, f32 step) {
    record.step = step;
    record.stepInverse = 1.0f / step;
    record.seconds = step * (1.0f / 60.0f);
    record.framesPerSecond = record.stepInverse * 60.0f;
    const u32 shift = core << 2 & 0x1f;
    nn::os::AtomicRef<u32> groups(timer.coreGroups);
    u32 old = groups.load(nn::os::MemoryOrder_Relaxed);
    while (!groups.compare_exchange_weak(old, (old & ~(0xfu << shift)) | group << shift)) {
    }
}

}  // namespace

f32 GetFrameStep() {
    const FrameTimer::CoreRecord* pRecord = GetCoreRecord();
    return pRecord != nullptr ? pRecord->step : s_pFrameTimer->step;
}

f32 GetFrameSeconds() {
    const FrameTimer::CoreRecord* pRecord = GetCoreRecord();
    return pRecord != nullptr ? pRecord->seconds : s_pFrameTimer->seconds;
}

TimeGroupScope::TimeGroupScope(u32 group) : m_Group(group) {
    if (group == 0 || !IsFrameThread(*s_pThreadSystem, *s_pThreadRegistry)) return;
    FrameTimer& timer = *s_pFrameTimer;
    const u32 core = GetCoreIndex(s_CoreIndexSlot);
    FrameTimer::CoreRecord& record = timer.cores[core < FrameTimer::CoreCount ? core : 0];
    f32 rate = 0.0f;
    if (record.groupCount < record.groupCapacity) {
        record.GetGroup(record.groupCount++) = group;
        rate = timer.GetGroupRate(group);
        SetCoreStep(timer, record, core, group, timer.groupScale * timer.stepRatio * rate);
    } else {
        rate = timer.GetGroupRate(record.GetGroup(record.groupCount - 1));
    }
    m_Rate = rate / timer.groupRates[0].rate;
}

TimeGroupScope::~TimeGroupScope() {
    if (m_Group == 0 || !IsFrameThread(*s_pThreadSystem, *s_pThreadRegistry)) return;
    FrameTimer& timer = *s_pFrameTimer;
    const u32 core = GetCoreIndex(s_CoreIndexSlot);
    FrameTimer::CoreRecord& record = timer.cores[core < FrameTimer::CoreCount ? core : 0];
    if (record.groupCount == 0) return;
    if (--record.groupCount == 0) {
        SetCoreStep(timer, record, core, 0, timer.groupScale * timer.groupRates[0].rate * timer.stepRatio);
    } else {
        const u32 group = record.GetGroup(record.groupCount - 1);
        SetCoreStep(timer, record, core, group, timer.groupScale * timer.stepRatio * timer.GetGroupRate(group));
    }
}

}  // namespace gsys
