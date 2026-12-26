// What a compaction works with: the jobs, their records and the work area (agl::HeapMover::Construct,
// agl::HeapMover::SetWork, agl::HeapMover::Destruct)
#include <cstring>

#include "agl/agl_CompactibleHeap.h"
#include "agl/agl_GPUMemBlock.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_Heap.h"

namespace agl {

namespace {

/// The free records are chained through their first word
HeapMoveRecord*& GetNextFree(HeapMoveRecord& record) { return *reinterpret_cast<HeapMoveRecord**>(&record); }

/// A job of no move (the rest as the memory has it: a compaction's start sets what it reads)
void ClearJob(HeapMoveJob& job) {
    job.state = HeapMoveJob::State::Chosen;
    job.lockedState = HeapMoveJob::State::Chosen;
    job.pSource = nullptr;
    job.pTarget = nullptr;
    job.flags = job.flags & ~HeapMoveJob::AllFlags;
    job.index = 0;
    job.alignment = 0;
    job.headerSize = 0;
    job.headPad = 0;
    job.size = 0;
    job.owner = 0;
    job.newAddress = 0;
    job.workAddress = 0;
    job.pRecord = nullptr;
    nn::os::InitializeMutex(&job.mutex, true, 0);
}

}  // namespace

void HeapMover::Construct(sead::Heap* pParent, s32 count) {
    constexpr s32 kAlignment = 8;
    nn::os::InitializeMutex(&mutex, true, 0);
    nn::os::InitializeMutex(&recordMutex, true, 0);
    jobCapacity = 0;
    pJobs = nullptr;
    jobCount = 0;
    sortBuffer = {};
    pComparator = nullptr;
    records = {};
    pFreeRecords = nullptr;
    pRecordStorage = nullptr;
    pCopier = nullptr;
    workAddress = 0;
    workSize = 0;
    readyAtStart = 0;
    minFrames = 0;
    movesReady = 0;
    pHeap = nullptr;
    if (count <= 0) return;

    const u64 size = static_cast<u64>(count);
    if (auto* pMade = static_cast<HeapMoveJob*>(detail::AllocHeapMemory(pParent, size * sizeof(HeapMoveJob), kAlignment))) {
        for (s32 i = 0; i < count; ++i) ClearJob(pMade[i]);
        jobCapacity = count;
        pJobs = pMade;
    }
    sortBuffer.allocBuffer(count, pParent, kAlignment);
    // the records, all free, and after them the array of those in use
    void* pMemory = detail::AllocHeapMemory(pParent, size * (sizeof(HeapMoveRecord) + sizeof(HeapMoveRecord*)), kAlignment);
    if (pMemory == nullptr) return;
    auto* pMade = static_cast<HeapMoveRecord*>(pMemory);
    for (s32 i = 0; i < count; ++i) GetNextFree(pMade[i]) = i + 1 < count ? &pMade[i + 1] : nullptr;
    pFreeRecords = pMade;
    pRecordStorage = pMade;
    records.setBuffer(count, reinterpret_cast<HeapMoveRecord**>(pMade + count));
}

void HeapMover::SetWork(u64 address, u64 size) {
    nn::os::LockMutex(&mutex);
    if (pHeap == nullptr) {
        jobCount = 0;
        workAddress = address;
        workSize = static_cast<u32>(size);
    }
    nn::os::UnlockMutex(&mutex);
}

void HeapMover::Destruct() {
    nn::os::LockMutex(&mutex);
    nn::os::LockMutex(&recordMutex);
    if (pJobs != nullptr) {
        for (s32 i = jobCapacity - 1; i >= 0; --i) nn::os::FinalizeMutex(&pJobs[i].mutex);
        sead::FreeOnHeap(pJobs, nullptr);
        pJobs = nullptr;
        jobCapacity = 0;
    }
    if (sortBuffer.mPtrs != nullptr) {
        sead::FreeOnHeap(sortBuffer.mPtrs, nullptr);
        sortBuffer = {};
    }
    if (records.mPtrs != nullptr) {
        // (the records in use need not go back to the free ones: the memory goes with both)
        sead::FreeOnHeap(pRecordStorage, nullptr);
        records = {};
        pFreeRecords = nullptr;
        pRecordStorage = nullptr;
    }
    nn::os::UnlockMutex(&recordMutex);
    nn::os::UnlockMutex(&mutex);
    nn::os::FinalizeMutex(&recordMutex);
    nn::os::FinalizeMutex(&mutex);
}

}  // namespace agl
