#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

/// A float to u32, saturating (NaN and below 0: 0)
u32 ConvertToU32Saturated(f32 value) {
    if (!(value > 0.0f)) return 0;
    return value >= 4294967296.0f ? 0xffffffffu : static_cast<u32>(value);
}

namespace {

/// The job's cost hint from its record count
u32 CalcJobHint(u32 mode, s32 count) {
    switch (mode) {
    case RenderJobHintMode::Half: return static_cast<u32>(count / 2);
    case RenderJobHintMode::Tenth: return ConvertToU32Saturated(static_cast<f32>(count) * 0.1f);
    case RenderJobHintMode::Times10: return static_cast<u32>(count) * 10u;
    default: return static_cast<u32>(count);
    }
}

}  // namespace

void RenderPipeline::CutQueueJobs(const void* pPass, RenderQueue* pQueue, const RenderPassKey* pKey) {
    if (pJobRecorder == nullptr || !NN_UTIL_HAS_ANY(recordFlags, PipelineRecordFlag::Jobs)) return;
    if ((pKey->itemMask & ~pQueue->requiredMask) != 0) return;
    if (recordsPerJob == 0) return;
    u32 jobs = static_cast<u32>(pQueue->recordCount) / recordsPerJob;
    if (static_cast<s32>(jobs) >= maxJobs) jobs = static_cast<u32>(maxJobs);
    if (static_cast<s32>(jobs) <= 0) return;

    const s32 n = static_cast<s32>(jobs);
    const s32 share = pQueue->recordCount / n;
    const s32 remainder = pQueue->recordCount - share * n;
    s32 start = 0;
    for (s32 j = 0; j < n; j++) {
        const s32 count = j == n - 1 ? share + remainder : share;
        u32 index = entryCounter++;
        if (index >= entryLimit) index = 0;
        RenderJobEntry& entry = pEntries[index];
        entry.pPass = pPass;
        entry.pQueue = pQueue;
        entry.pKey = pKey;
        entry.range.start = start;
        entry.range.count = count;
        entry.hint = CalcJobHint(pKey->jobHintMode, count);
        const s32 pointer = jobCount++;
        if (pointer < pointerLimit) ppPointers[pointer] = &entry;
        start += count;
    }
}

const RenderJobEntry* RenderPipeline::NextJob() {
    const s32 index = runCounter++;
    if (index >= jobCount) return nullptr;
    return &pEntries[static_cast<u32>(index) < entryLimit ? index : 0];
}

}  // namespace gsys
