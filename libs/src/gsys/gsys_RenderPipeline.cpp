#include "gsys/gsys_RenderPipeline.h"

#include <array>
#include <compare>

namespace gsys {

namespace {

constexpr u64 SortKey_BuildBits = 0xfull << 44;   // bits 44..47: cleared by the build, then bit 45
constexpr u64 SortKey_Bit45 = 1ull << 45;
constexpr s32 SortKey_ClassShift = 62;            // bits 62..63: the key's class
constexpr u64 SortKey_Class10 = 2;
constexpr u64 SortKey_Class00 = 0;
constexpr u16 RecordState_KeyBit45 = 1u << 11;
constexpr u16 ItemFlag_KeepsRequired = 1u << 8;   // the record's mask stays in the queue's required mask
constexpr u16 MaterialGroupIdMask = 0x1fff;
constexpr u16 NoGroup = 0xffff;

/// The core index: the TLS slot's value - 1, or the core number when it holds none
u32 GetCoreIndex(nn::os::TlsSlot slot) {
    const u64 value = nn::os::GetTlsValue(slot);
    if (value == 0) return static_cast<u32>(nn::os::GetCurrentCoreNumber());
    return static_cast<u32>(value) - 1;
}

/// The heap sort (1-based) of the build's three orders. order(a, b) < 0: a sorts before b. An unordered pair (a NaN
/// depth) neither takes the right child nor stops the sift, as the engine's compares.
template <class T, class Order>
void HeapSort(T** ppItems, s32 count, Order order) {
    T** heap = ppItems - 1;
    auto sift = [&](s32 at, T* item, s32 size) {
        for (s32 child = at * 2; child <= size; child = at * 2) {
            if (child < size && order(heap[child], heap[child + 1]) < 0) child++;
            if (order(item, heap[child]) >= 0) break;
            heap[at] = heap[child];
            at = child;
        }
        heap[at] = item;
    };
    for (s32 i = count / 2; i > 0; i--) sift(i, heap[i], count);
    for (s32 size = count - 1; size >= 1; size--) {
        T* last = heap[size + 1];
        heap[size + 1] = heap[1];
        sift(1, last, size);
    }
}

/// The job's cost hint from its record count
u32 CalcJobHint(u32 mode, s32 count) {
    switch (mode) {
    case ShadowJobHintMode::Half: return static_cast<u32>(count / 2);
    case ShadowJobHintMode::Tenth: {
        const f32 tenth = static_cast<f32>(count) * 0.1f;
        if (!(tenth > 0.0f)) return 0;
        return tenth >= 4294967296.0f ? 0xffffffffu : static_cast<u32>(tenth);
    }
    case ShadowJobHintMode::Times10: return static_cast<u32>(count) * 10u;
    default: return static_cast<u32>(count);
    }
}

}  // namespace

void SortRecordsByKey(ShapeListRecord** ppRecords, s32 count) {
    if (count < 2) return;
    HeapSort(ppRecords, count, [](const ShapeListRecord* a, const ShapeListRecord* b) { return a->sortKey <=> b->sortKey; });
}

void RenderQueue::Finish() {
    bool hasClass10 = false;
    bool hasClass00 = false;
    for (s32 i = 0; i < recordCount; i++) {
        ShapeListRecord& record = *ppRecords[i];
        const ShapeListItem& item = *record.pItem;
        const u64 key = record.sortKey;
        const bool bit45 = (flags & Flag_KeyBit45) != 0 && (record.state & RecordState_KeyBit45) != 0 &&
                           ((item.unk28 >> (itemBit & 31)) & 1) == 0;
        record.sortKey = (key & ~SortKey_BuildBits) | (bit45 ? SortKey_Bit45 : 0);
        const u64 keyClass = key >> SortKey_ClassShift;
        hasClass10 |= keyClass == SortKey_Class10;
        hasClass00 |= keyClass == SortKey_Class00;
        presentMask |= record.mask;
        if ((item.flags & ItemFlag_KeepsRequired) == 0) requiredMask &= ~record.mask;
        itemBits |= item.unk10;
    }
    flags = static_cast<u8>((flags & ~(Flag_HasKeyTop10 | Flag_HasKeyTop00)) | (hasClass10 ? Flag_HasKeyTop10 : 0) |
                            (hasClass00 ? Flag_HasKeyTop00 : 0));
    if (sortMode >= 0 && sortMode <= SortMode_Last) SortRecordsByKey(ppRecords, recordCount);
}

void MaterialGroupList::Build(u16 viewBlockIndex) {
    std::array<u16, MaterialGroupIdMask + 1> groupOfId;   // only the ids of the records are read
    auto groupId = [](const ShapeListRecord& record) -> u16 {
        const ShapeListItem& item = *record.pItem;
        return item.pModel->pParams->pMaterials[item.materialIndex].groupId & MaterialGroupIdMask;
    };
    count = 0;
    for (const RenderQueue* pQueue : {pFirst, pSecond}) {
        for (s32 i = 0; i < pQueue->recordCount; i++) groupOfId[groupId(*pQueue->ppRecords[i])] = NoGroup;
    }
    for (const RenderQueue* pQueue : {pFirst, pSecond}) {
        for (s32 i = 0; i < pQueue->recordCount; i++) {
            ShapeListRecord& record = *pQueue->ppRecords[i];
            const ShapeListItemModel& model = *record.pItem->pModel;
            const u16 id = groupId(record);
            const f32 depth = model.pViews[viewBlockIndex].unk60 + model.pSphere[3];
            const u16 minKey = static_cast<u16>(record.sortKey >> 48);
            const u16 group = groupOfId[id];
            if (group == NoGroup) {
                // a new group (count stays when the list is full: the next new group takes the same index)
                const u16 index = static_cast<u16>(count);
                record.subIndex = index;
                groupOfId[id] = index;
                MaterialGroup& entry = pEntries[static_cast<u32>(count) < entryLimit ? count : 0];
                entry.index = index;
                entry.depth = depth;
                entry.minKey = minKey;
                if (count < capacity) ppList[count++] = &entry;
            } else {
                record.subIndex = group;
                MaterialGroup& entry = pEntries[group < entryLimit ? group : 0];
                if (!(entry.depth > depth)) entry.depth = depth;
                if (entry.minKey > minKey) entry.minKey = minKey;
            }
        }
    }
    if (count < 2) return;
    HeapSort(ppList, count, [](const MaterialGroup* a, const MaterialGroup* b) {
        if (a->depth == b->depth) return std::partial_ordering(a->minKey <=> b->minKey);
        return a->depth <=> b->depth;
    });
}

void RenderPipeline::GatherQueueSet(s32 claim) {
    RenderQueueSet& set = pQueueSets[static_cast<u32>(claim) < queueSetCount ? claim : 0];
    set.materialGroups.Build(set.viewBlockIndex);
    const bool config13 = (pConfigPipeline->pPassConfig->flags & RenderPassConfig::Flag_QueueSet13) != 0;
    set.flags = static_cast<u8>((set.flags & ~RenderQueueSet::Flag_PassConfig13) |
                                (config13 ? RenderQueueSet::Flag_PassConfig13 : 0));
    for (s32 q = 0; q < RenderQueueCount; q++) {
        RenderQueue& queue = set.queues[q];
        if (queue.recordCount < 1) continue;
        queue.sortMode = sortModes[q];
        const s32 index = listCount++;
        if (index < listCapacity) ppList[index] = &queue;
    }
}

void RenderPipeline::SortQueueList() {
    HeapSort(ppList, listCount, [](const RenderQueue* a, const RenderQueue* b) { return b->recordCount <=> a->recordCount; });
}

void RenderPipelineManager::BuildDrawQueues(nn::os::TlsSlot coreSlot) {
    // the setups
    const s32 count = pipelineCount;
    for (s32 i = 0; i < count; i++) {
        const u32 bit = 1u << (i & 31);
        const bool claimed = (setupStarted & bit) != 0;
        setupStarted |= bit;
        if (claimed) continue;
        ppPipelines[i]->SetupQueues();
        setupDone |= bit;
    }
    const u32 allPipelines = ~(0xffffffffu << (count & 31));
    nn::os::YieldThread();

    // the queue sets' gather
    for (s32 i = 0; i < pipelineCount; i++) {
        RenderPipeline& pipeline = *ppPipelines[i];
        GetCoreIndex(coreSlot);   // (read and not used)
        s32 claim = pipeline.gatherClaims++;
        bool gathered = claim == 0 && pipeline.gatherCount == 0;
        if (claim < pipeline.gatherCount) {
            s32 mine = 0;
            do {
                pipeline.GatherQueueSet(claim);
                mine++;
                claim = pipeline.gatherClaims++;
            } while (claim < pipeline.gatherCount);
            const s32 before = pipeline.gathersDone;
            pipeline.gathersDone += mine;
            if (pipeline.gatherCount - before == mine) {
                // this thread completed the pipeline's gather
                pipeline.flags3200 &= ~RenderPipeline::Flag3200_GatherPending;
                if (pipeline.listCount >= 2) pipeline.SortQueueList();
                gathered = true;
            }
        }
        if (gathered) gatherDone |= 1u << (i & 31);
    }
    nn::os::YieldThread();

    // the listed queues' finish, until every pipeline is set up and gathered
    for (;;) {
        const u32 setup = setupDone;
        const u32 gather = gatherDone;
        for (s32 i = 0; i < pipelineCount; i++) {
            const u32 bit = 1u << (i & 31);
            if ((setup & bit) == 0 || (gather & bit) == 0) continue;
            RenderPipeline& pipeline = *ppPipelines[i];
            GetCoreIndex(coreSlot);   // (read and not used)
            s32 claim = pipeline.finishClaims++;
            if (claim >= pipeline.listCount) continue;
            s32 mine = 0;
            do {
                RenderQueue& queue = *pipeline.ppList[claim];
                if (queue.recordCount >= 1) queue.Finish();
                mine++;
                claim = pipeline.finishClaims++;
            } while (claim < pipeline.listCount);
            pipeline.finishesDone += mine;
        }
        nn::os::YieldThread();
        for (s32 i = 0; i < pipelineCount; i++) {
            RenderPipeline& pipeline = *ppPipelines[i];
            RenderViewUpdateArg arg;
            arg.coreIndex = GetCoreIndex(coreSlot);
            pipeline.UpdateViews(arg);
        }
        nn::os::YieldThread();
        if (gather == allPipelines && setup == allPipelines) return;
        WaitForPipelines();
    }
}

void RenderPipeline::CutQueueJobs(const void* pPass, RenderQueue* pQueue, const CascadePassKey* pKey) {
    if (jobList == 0 || (jobFlags3b19 & JobFlags3b19_Jobs) == 0) return;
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
