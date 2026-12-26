// aglTextureDataMgr::CompactibleHeap's compaction: the worker's step (agl::CompactibleHeap::Compact), the start of a
// compaction (texheap_compaction_start), its three steps (texheap_compaction_move_a, _b, _c), the heap's largest free parts
// (texheap_find_free, f_83538730, f_83538830, f_83538b10) and the tables' walk the Compaction thread may ask for
// (f_83538650, f_83538970). The movers' copies of a moved block go to the host (CopyMovedBytes), which gives the same
// bytes without backing pages that were never written (docs/direct/texture-streaming.md).
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "agl/agl_CompactibleHeap.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "nn/os/os_Thread.h"
#include "nn/os/os_Tick.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

namespace {

/// The waits between two asks for the heap's write lock, in ns, by the worker's mode (1 to 6; others: 1 ns)
constexpr s64 LockWaits[6] = {100, 100000, 1000000, 2000000, 4000000, 8000000};
constexpr u64 ReservedFront = 0x38;   // a free block taken while the moves run keeps this much free before it
constexpr s32 HistoryLength = 256;
constexpr s32 MaxRepeat = 0x7f;

/// A wait's ticks (the SDK's TimeSpan to Tick, as the engine has it inline)
s64 TicksOf(s64 ns) {
    static const s64 s_Frequency = nn::os::GetSystemTickFrequency();
    const s64 frequency = s_Frequency;
    const s64 limit = frequency != 0 ? INT64_MAX / frequency : 0;
    if (ns <= limit) return frequency * ns / 1000000000;
    if (ns <= limit * 1000) return frequency * (ns / 1000) / 1000000;
    if (ns > limit * 1000000) return 0;
    return frequency * (ns / 1000000) / 1000;
}

u32 HighestBitOf(u32 bits) { return 31u - static_cast<u32>(__builtin_clz(bits)); }

HeapBlock* Neighbour(HeapBlock* p, bool before) {
    const s32 units = before ? p->prev : p->next;
    return units != 0 ? p->At(units) : nullptr;
}

/// Where an allocation of the size goes in a free block, from its end (step -1) or its start (1); none: false
bool PlaceIn(const HeapBlock& block, u64 size, s32 step, s64* pOffset) {
    if (step == -1) {
        const s64 front = static_cast<s64>(nn::util::AlignDown(block.address - size + block.size, 8) - block.address);
        if (front < 0) return false;
        *pOffset = -front;
        return true;
    }
    if (step == 1) {
        const s64 front = static_cast<s64>(nn::util::AlignUp(block.address, 8) - block.address);
        if (static_cast<s64>(block.size) < front + static_cast<s64>(size)) return false;
        *pOffset = front;
        return true;
    }
    return false;
}

/// FindFree's kept parts: a min-heap by their bytes (the root the least)
struct FreePart {
    HeapBlock* pBlock;
    u64 usable;
};

void SiftUp(FreePart* pParts, s32 count, s32 index) {
    if (index <= 0 || index >= count) return;
    const FreePart part = pParts[index];
    while (index > 0) {
        const s32 parent = (index + 1) / 2 - 1;
        if (pParts[parent].usable <= part.usable) break;
        pParts[index] = pParts[parent];
        index = parent;
    }
    pParts[index] = part;
}

void SiftDown(FreePart* pParts, s32 count, s32 index) {
    if (index < 0 || index >= count) return;
    const FreePart part = pParts[index];
    for (;;) {
        const s32 left = 2 * index + 1;
        const s32 right = left + 1;
        if (left >= count) break;
        const s32 child = right < count && pParts[left].usable > pParts[right].usable ? right : left;
        if (part.usable <= pParts[child].usable) break;
        pParts[index] = pParts[child];
        index = child;
    }
    pParts[index] = part;
}

/// The moves in the comparator's order (heapsort, 1-based, as the engine sorts them)
void SortMoves(HeapMoveJob** ppJobs, s32 count, const HeapMoveComparator& comparator) {
    HeapMoveJob** a = ppJobs - 1;
    const auto compare = [&comparator](const HeapMoveJob* pFirst, const HeapMoveJob* pSecond) {
        return comparator.Compare(pFirst->workAddress, pSecond->workAddress);
    };
    const s32 n = count;
    for (s32 top = n >> 1; top > 0; --top) {
        HeapMoveJob* pPlaced = a[top];
        s32 hole = top;
        s32 child = 2 * top;
        while (child <= n) {
            s32 pick = child;
            if (child < n && compare(a[child], a[child + 1]) < 0) pick = child + 1;
            if (compare(pPlaced, a[pick]) >= 0) break;
            a[hole] = a[pick];
            hole = pick;
            child = 2 * pick;
        }
        a[hole] = pPlaced;
    }
    HeapMoveJob* pPlaced = a[n];
    a[n] = a[1];
    if (n != 2) {
        s32 end = n;
        do {
            const s32 size = end - 1;
            s32 hole = 1;
            s32 child = 2;
            for (;;) {
                s32 pick = child;
                if (size > child && compare(a[child], a[child + 1]) < 0) pick = child + 1;
                if (compare(pPlaced, a[pick]) >= 0) break;
                a[hole] = a[pick];
                hole = pick;
                child = 2 * pick;
                if (end <= child) break;
            }
            a[hole] = pPlaced;
            pPlaced = a[size];
            a[size] = a[1];
            end = size;
        } while (end > 2);
    }
    a[1] = pPlaced;
}

/// The job's flags given its block's (locked, evictable, the two others)
HeapMoveJobFlag JobFlagsOf(HeapMoveJobFlag jobFlags, HeapBlockFlag blockFlags) {
    using JobFlag = HeapMoveJobFlag;
    using nn::util::WithFlags;
    JobFlag flags = (jobFlags & ~(JobFlag::Active | JobFlag::Locked)) | JobFlag::Active;
    flags = WithFlags(flags, JobFlag::Evictable, NN_UTIL_HAS_ANY(blockFlags, HeapBlockFlag::Evictable));
    flags = WithFlags(flags, JobFlag::Unk3, NN_UTIL_HAS_ANY(blockFlags, HeapBlockFlag::Unk2));
    flags = WithFlags(flags, JobFlag::Freed, NN_UTIL_HAS_ANY(blockFlags, HeapBlockFlag::Freed));
    return flags;
}

/// A target block given its job's flags (the job's back)
void GiveTarget(HeapBlock& target, const HeapMoveJob& job) {
    target.info.use.owner = job.owner;
    using nn::util::WithFlags;
    target.flags = WithFlags(target.flags, HeapBlockFlag::Freed, NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Freed));
    target.flags = WithFlags(target.flags, HeapBlockFlag::Evictable, NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Evictable));
    target.flags = WithFlags(target.flags, HeapBlockFlag::Unk2, NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Unk3));
    target.job = job.index;
}

void SetRecordActive(HeapMoveRecord& record, const HeapMoveJob& job) {
    // (the job's Active is the record's, the same bit)
    record.flags = (record.flags & ~(HeapMoveRecordFlag::Active | HeapMoveRecordFlag::Applied)) |
                   static_cast<HeapMoveRecordFlag>(nn::util::ToUnderlying(job.flags & HeapMoveJobFlag::Active));
}

void ReleaseHeap(HeapMover& mover, CompactibleHeap* pHeap) {
    CompactibleHeap* pExpected = pHeap;
    __atomic_compare_exchange_n(&mover.pHeap, &pExpected, nullptr, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

void ClearFrames(HeapCompaction& state) { __atomic_exchange_n(&state.frames, 0u, __ATOMIC_SEQ_CST); }

}  // namespace

// ---- the worker ----

bool CompactibleHeap::Compact(u32 direction, u32 selection, bool fromEnd, bool wholeRange, u8 mode) {
    HeapMover& mover = GetMover();
    CompactibleHeap* pBusy = __atomic_load_n(&mover.pHeap, __ATOMIC_RELAXED);
    if (pBusy != nullptr && pBusy != this) return false;
    nn::os::LockMutex(&mover.mutex);
    m_pCompaction->modeAndFlag = static_cast<u8>((m_pCompaction->modeAndFlag & 0x80) | (mode & 0x7f));
    bool ran = true;
    switch (m_pCompaction->state) {
    case HeapCompaction::State::Idle:
        if (mover.workAddress == 0 || !StartCompaction(direction, selection, fromEnd, wholeRange)) {
            ran = false;
            break;
        }
        MoveToWork();
        break;
    case HeapCompaction::State::ToWork:
        MoveToWork();
        break;
    case HeapCompaction::State::ToTargets:
        MoveToTargets();
        break;
    case HeapCompaction::State::Finish:
        FinishMoves();
        break;
    default:
        break;
    }
    nn::os::UnlockMutex(&mover.mutex);
    return ran;
}

void CompactibleHeap::AcquireWriteLockWaiting() {
    const u32 mode = static_cast<u32>(m_pCompaction->modeAndFlag & 0x7f) - 1;
    const s64 ticks = TicksOf(mode <= 5 ? LockWaits[mode] : 1);
    while (!nn::os::TryAcquireWriteLock(&m_Lock)) nn::os::SleepThread(nn::os::ConvertToTimeSpan(ticks));
}

void CompactibleHeap::CopyMoved(u64 to, u64 from, u64 size) {
    // (the mover's copier: none, HeapMover::pCopier)
    if (m_IsGpuOnly) CopyMovedBytes(to, from, size);
}

// ---- a compaction's start: the moves chosen ----

bool CompactibleHeap::StartCompaction(u32 direction, u32 selection, bool fromEnd, bool wholeRange) {
    HeapMover& mover = GetMover();
    CompactibleHeap* pNone = nullptr;
    if (!__atomic_compare_exchange_n(&mover.pHeap, &pNone, this, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return false;
    AcquireWriteLockWaiting();
    HeapCompaction& state = *m_pCompaction;
    const bool sorted = NN_UTIL_HAS_ANY(m_Mode, Mode::SortedFree);
    HeapBlock* const pLowFree = FindAbove(*m_pFreeTable, m_pHead->address, sorted, true);
    HeapBlock* const pHighFree = FindBelow(*m_pFreeTable, m_pTail->address - 1, sorted, true);

    // the direction: given, or (3) the other one than last time, unless the free space says which
    u32 toward = direction;
    HeapBlock* pLargest = nullptr;
    HeapBlock* pFrom = nullptr;
    bool decided = false;
    if (direction == 3) {
        if (pLowFree == pHighFree) {
            state.failures = 0;
            ReleaseHeap(mover, this);
            nn::os::ReleaseWriteLock(&m_Lock);
            return false;
        }
        toward = state.direction ^ 3;
        if (state.failures == 0) {
            HeapBlock* pFirst = FindFree(1, nullptr, 0);
            HeapBlock* pSecond = FindFree(1, nullptr, 1);
            pLargest = pFirst;
            const u64 range = m_pTail->address - m_pHead->address;
            if (static_cast<s64>(pFirst->size) < static_cast<s64>(pSecond->size << 6) && pSecond->size > (range >> 10)) {
                // a second free part of note: the moves fill it, toward the largest
                pFrom = pSecond;
                toward = pSecond->address < pFirst->address ? 1 : 2;
                decided = true;
            } else if (!NN_UTIL_HAS_ANY(pLowFree->At(pLowFree->next)->flags, HeapBlockFlag::Evictable)) {
                toward = 1;
                decided = true;
            } else if (NN_UTIL_HAS_ANY(pHighFree->At(pHighFree->prev)->flags, HeapBlockFlag::Evictable)) {
                toward = 2;
                decided = true;
            }
        }
    }
    if (!decided) pFrom = nullptr;
    state.direction = static_cast<u8>(toward);

    // the walk: from the first free block (or the bound) toward the other bound, stopping at the last free block
    const bool down = toward == 2;
    HeapBlock* const pFar = down ? m_pHead : m_pTail;
    HeapBlock* const pStop = down ? pLowFree : pHighFree;
    const s32 step = down ? -1 : 1;
    const auto findFree = [this, sorted, down](u64 address) {
        return down ? FindBelow(*m_pFreeTable, address, sorted, true) : FindAbove(*m_pFreeTable, address, sorted, true);
    };
    if (wholeRange) {
        pFrom = Neighbour(down ? m_pTail : m_pHead, down);
    } else if (pFrom == nullptr) {
        pFrom = findFree(down ? m_pTail->address - 1 : m_pHead->address);
    }
    if (pStop == nullptr || pFrom == nullptr) {
        ReleaseHeap(mover, this);
        nn::os::ReleaseWriteLock(&m_Lock);
        return false;
    }
    const bool useWork = static_cast<s8>(state.modeAndFlag) < 0;
    if (pLargest == nullptr) pLargest = FindFree(1, nullptr, 0);
    state.state = HeapCompaction::State::ToWork;
    u64 work = mover.workSize;
    mover.jobCount = 0;
    const u64 largestSize = pLargest->size;

    // the free blocks' records given back, and the jobs gone
    const auto dropJobs = [this, &mover] {
        for (u32 i = 0; i < static_cast<u32>(mover.jobCount); ++i) {
            HeapMoveJob* pJob = mover.GetJob(i);
            HeapBlock* pSource = pJob->pSource;
            const u64 size = pSource->size;
            m_FreeSize += size;
            FreeBlock(*pSource);
            // (the heap's free hook: none for these heaps)
            pJob->pSource = nullptr;
        }
        mover.jobCount = 0;
    };

    HeapBlock* p = pFrom;
    if (p != pFar && (wholeRange || p != pStop)) {
        u64 room = useWork ? work : 0;   // the free blocks' bytes held for the moves
        s32 moves = 0;
        bool restarted = wholeRange;
        for (;;) {
            bool advance = true;
            if (p->magic == HeapBlock::Magic::Free) {
                if (room == 0) {
                    restarted = false;
                } else {
                    // a free block held while the moves run: taken, all but its front (or part of the largest)
                    const u32 index = static_cast<u32>(mover.jobCount);
                    HeapMoveJob& job = mover.pJobs[index];
                    mover.jobCount = static_cast<s32>(index + 1);
                    HeapMoveJob* pJob = mover.GetJob(index);
                    const u64 held = p->size - ReservedFront;
                    s64 offset = 0;
                    if (p == pLargest) {
                        const u64 half = (held < room ? held : room) >> 1;
                        p = TakeBlock(*p, half, PlaceIn(*p, half, step, &offset) ? offset : 0, 8, 0, false);
                        room = 0;
                    } else if (held < room) {
                        TakeBlock(*p, held, static_cast<s64>(ReservedFront), 8, 0, false);
                        room -= held;
                    } else {
                        p = TakeBlock(*p, room, PlaceIn(*p, room, step, &offset) ? offset : 0, 8, 0, false);
                        room = 0;
                    }
                    job.state = HeapMoveJob::State::Reserved;
                    job.lockedState = HeapMoveJob::State::Reserved;
                    job.pSource = p;
                    job.pTarget = nullptr;
                    pJob->flags = (pJob->flags & ~HeapMoveJob::AllFlags) | HeapMoveJobFlag::Freed;
                    pJob->index = static_cast<u8>(index + 1);
                    job.size = 0;
                    job.owner = 0;
                    job.alignment = 0;
                    job.headerSize = 0;
                    job.headPad = 0;
                    job.newAddress = 0;
                    job.workAddress = 0;
                    job.pRecord = nullptr;
                    p->job = pJob->index;
                    if (mover.jobCapacity == mover.jobCount) break;
                    restarted = false;
                }
            } else {
                // a used block: one of those the selection moves?
                bool candidate = true;
                if (!(selection == 3 && !restarted)) {
                    const bool wanted = selection == 1 && !restarted;
                    const bool evictable = NN_UTIL_HAS_ANY(p->flags, HeapBlockFlag::Evictable);
                    if (toward == 2) {
                        candidate = fromEnd ? wanted : wanted == evictable;
                    } else if (toward == 1) {
                        candidate = fromEnd ? wanted : wanted != evictable;
                    }
                }
                if (candidate) {
                    const u64 alignment = u64{1} << ((static_cast<u8>(p->flags) >> HeapBlock::AlignmentShift) + 1);
                    const u64 payload = p->size - (static_cast<u64>(p->headPad) + p->info.use.tailPad);
                    const u64 need = payload + alignment;
                    if (!NN_UTIL_HAS_ANY(p->flags, HeapBlockFlag::Locked) && static_cast<s64>(work - need) >= 0) {
                        const u32 index = static_cast<u32>(mover.jobCount);
                        HeapMoveJob& job = mover.pJobs[index];
                        mover.jobCount = static_cast<s32>(index + 1);
                        HeapMoveJob* pJob = mover.GetJob(index);
                        const bool big = fromEnd || static_cast<s64>(p->size) > static_cast<s64>(largestSize);
                        job.state = HeapMoveJob::State::Chosen;
                        job.lockedState = HeapMoveJob::State::Chosen;
                        job.pSource = p;
                        job.pTarget = nullptr;
                        pJob->flags = JobFlagsOf(pJob->flags, p->flags);
                        pJob->alignment = static_cast<s32>(alignment);
                        pJob->index = static_cast<u8>(index + 1);
                        job.headerSize = p->info.use.headerSize;
                        job.size = payload;
                        job.headPad = p->headPad;
                        job.newAddress = 0;
                        job.workAddress = 0;
                        job.pRecord = nullptr;
                        job.owner = p->info.use.owner;
                        // (placed from the end: a large one moving toward the end, a small evictable one)
                        if (big ? down : NN_UTIL_HAS_ANY(pJob->flags, HeapMoveJobFlag::Evictable)) pJob->alignment = -pJob->alignment;
                        p->job = pJob->index;
                        work -= need;
                        if (mover.jobCapacity == mover.jobCount) break;
                        room = static_cast<s64>(room - need) > 0 ? room - need : 0;
                        if (++moves >= mover.records.mPtrNumMax) break;
                        restarted = false;
                    } else {
                        // locked, or no room left in the work area
                        if (work != mover.workSize) break;
                        // (nothing moves yet: the free blocks held so far let go, and the walk starts again past it)
                        room = useWork ? work : 0;
                        dropJobs();
                        if (wholeRange) {
                            restarted = true;
                        } else {
                            HeapBlock* pNext = findFree(p->address);
                            if (pNext == nullptr) break;
                            p = pNext;
                            if (findFree(p->address) == nullptr) break;
                            restarted = false;
                        }
                    }
                }
            }
            if (!advance) continue;
            p = Neighbour(p, down);
            if (p == pFar) break;
            if (!(wholeRange || p != pStop)) break;
        }
        if (work == mover.workSize) dropJobs();
    } else {
        mover.jobCount = 0;
    }
    nn::os::ReleaseWriteLock(&m_Lock);
    if (mover.jobCount == 0) {
        state.state = HeapCompaction::State::Idle;
        ReleaseHeap(mover, this);
        return false;
    }

    // the moves' records, for the frame update
    nn::os::LockMutex(&mover.recordMutex);
    for (s32 i = 0; i < mover.records.mPtrNum; ++i) {
        HeapMoveRecord* pRecord = mover.records.mPtrs[i];
        *reinterpret_cast<HeapMoveRecord**>(pRecord) = mover.pFreeRecords;
        mover.pFreeRecords = pRecord;
    }
    mover.records.mPtrNum = 0;
    for (u32 i = 0; i < static_cast<u32>(mover.jobCount); ++i) {
        HeapMoveJob& job = *mover.GetJob(i);
        if (!NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) continue;
        nn::os::LockMutex(&job.mutex);
        if (NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) {
            HeapMoveRecord* pRecord = mover.pFreeRecords;
            if (pRecord != nullptr) mover.pFreeRecords = *reinterpret_cast<HeapMoveRecord**>(pRecord);
            std::memset(static_cast<void*>(pRecord), 0, sizeof(HeapMoveRecord));
            mover.records.pushBack(pRecord);
            job.pRecord = pRecord;
            pRecord->pJob = &job;
            pRecord->size = job.size;
            pRecord->alignment = static_cast<u32>(job.alignment < 0 ? -job.alignment : job.alignment);
            pRecord->headerSize = job.headerSize;
            pRecord->owner = job.owner;
        }
        nn::os::UnlockMutex(&job.mutex);
    }
    if ((mover.readyAtStart & 1) != 0) {
        for (u32 i = 0; i < static_cast<u32>(mover.jobCount); ++i) {
            HeapMoveJob& job = *mover.GetJob(i);
            if (!NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) continue;
            nn::os::LockMutex(&job.mutex);
            if (NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) {
                HeapMoveRecord& record = *job.pRecord;
                record.state = 0;
                record.oldAddress = job.pSource->address + job.pSource->headPad;
                record.newAddress = 0;
                SetRecordActive(record, job);
            }
            nn::os::UnlockMutex(&job.mutex);
        }
        mover.movesReady = 1;
    }
    nn::os::UnlockMutex(&mover.recordMutex);
    ClearFrames(state);
    return true;
}

// ---- its steps ----

bool CompactibleHeap::MoveToWork() {
    HeapCompaction& state = *m_pCompaction;
    HeapMover& mover = *state.pMover;
    if (state.frames < mover.minFrames || (mover.movesReady & 1) != 0) return false;
    // each moved allocation copied into the work area, one after the other
    u64 cursor = mover.workAddress;
    for (u32 i = 0; i < static_cast<u32>(mover.jobCount); ++i) {
        HeapMoveJob& job = *mover.GetJob(i);
        if (!NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) continue;
        nn::os::LockMutex(&job.mutex);
        if (NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) {
            const u64 mask = static_cast<u32>((job.alignment < 0 ? -job.alignment : job.alignment) - 1);
            job.workAddress = ((job.headerSize + cursor + mask) & ~mask) - job.headerSize;
            job.state = HeapMoveJob::State::ToWork;
            job.lockedState = HeapMoveJob::State::ToWork;
            CopyMoved(job.workAddress, job.pSource->address + job.headPad, job.size);
            job.state = HeapMoveJob::State::Moved;
            nn::os::YieldThread();
            cursor = job.size + job.workAddress;
        }
        nn::os::UnlockMutex(&job.mutex);
    }
    nn::os::LockMutex(&mover.recordMutex);
    for (u32 i = 0; i < static_cast<u32>(mover.jobCount); ++i) {
        HeapMoveJob& job = *mover.GetJob(i);
        if (!NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) continue;
        nn::os::LockMutex(&job.mutex);
        if (NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) {
            HeapMoveRecord& record = *job.pRecord;
            record.oldAddress = job.pSource->address + job.pSource->headPad;
            record.state = 1;
            record.newAddress = job.workAddress;
            SetRecordActive(record, job);
        }
        nn::os::UnlockMutex(&job.mutex);
    }
    mover.movesReady = 1;
    nn::os::UnlockMutex(&mover.recordMutex);
    state.state = HeapCompaction::State::ToTargets;
    ClearFrames(state);
    return true;
}

bool CompactibleHeap::MoveToTargets() {
    HeapCompaction& state = *m_pCompaction;
    if (state.frames < 4) return false;
    HeapMover& mover = *state.pMover;
    if ((mover.movesReady & 1) != 0) return false;

    // the history of the first moved block: the same blocks moving round again is no progress
    bool repeating = false;
    for (u32 i = 0; i != static_cast<u32>(mover.jobCount); ++i) {
        const HeapMoveJob& job = mover.pJobs[i];
        if (!NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active) || job.pSource == nullptr) continue;
        const s32 at = state.historyIndex;
        const u64 value = job.pSource->address - reinterpret_cast<u64>(this);
        state.history[at] = value;
        const auto wrapped = [](s32 index) { return index < 0 ? index + HistoryLength : index; };
        const s32 last = at - 1;
        s32 distance = 1;
        for (;;) {
            if (value == state.history[wrapped(at - distance)]) {
                if (distance < 2) {
                    repeating = true;
                    break;
                }
                // (the distance's run before it the same?)
                const s32 base = last + (at - distance < 0 ? HistoryLength : 0) - distance;
                s32 compared = 2;
                s32 back = 0;
                u64 newer;
                u64 older;
                bool more;
                do {
                    newer = state.history[wrapped(last + back)];
                    older = state.history[wrapped(base + back)];
                    more = newer == older && compared < distance;
                    ++compared;
                    --back;
                } while (more);
                if (newer == older) {
                    repeating = true;
                    break;
                }
                distance += -back - 1;
            }
            const bool further = distance < MaxRepeat;
            ++distance;
            if (!further) {
                state.historyIndex = (state.historyIndex + 1) & 0xff;
                break;
            }
        }
        break;
    }

    AcquireWriteLockWaiting();
    bool failed = false;
    if (mover.jobCount == 0) {
        mover.sortBuffer.mPtrNum = 0;
    } else {
        for (s32 i = 0; i != mover.jobCount; ++i) {
            if (NN_UTIL_HAS_ALL(mover.pJobs[i].flags, HeapMoveJobFlag::Active | HeapMoveJobFlag::Locked)) {
                // (one is being written: later)
                state.failures = static_cast<u8>((state.failures < 6 ? state.failures : 6) + 1);
                nn::os::ReleaseWriteLock(&m_Lock);
                return false;
            }
        }
        // the old blocks freed (a block written while it was copied, copied again first)
        for (u32 i = 0; i < static_cast<u32>(mover.jobCount); ++i) {
            HeapMoveJob& job = *mover.GetJob(i);
            HeapBlock* pSource = job.pSource;
            if (pSource == nullptr) continue;
            if (job.lockedState == HeapMoveJob::State::Moved) {
                job.lockedState = HeapMoveJob::State::ToWorkAgain;
                job.state = HeapMoveJob::State::ToWorkAgain;
                CopyMoved(job.workAddress, job.pSource->address + job.headPad, job.size);
                job.state = HeapMoveJob::State::MovedAgain;
                pSource = job.pSource;
            }
            const u64 size = pSource->size;
            m_FreeSize += size;
            FreeBlock(*pSource);
            // (the heap's free hook: none for these heaps)
            job.pSource = nullptr;
        }
        const u8 toward = state.direction;
        mover.sortBuffer.mPtrNum = 0;
        if (mover.jobCount != 0) {
            // the moves without a new block yet, in the comparator's order if there is one
            for (u32 i = 0; i < static_cast<u32>(mover.jobCount); ++i) {
                HeapMoveJob* pJob = mover.GetJob(i);
                const HeapMoveJob& job = mover.pJobs[i];
                if (!NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) continue;
                if (job.newAddress == 0 && mover.sortBuffer.mPtrNum < mover.sortBuffer.mPtrNumMax)
                    mover.sortBuffer.mPtrs[mover.sortBuffer.mPtrNum++] = pJob;
            }
            auto** ppJobs = reinterpret_cast<HeapMoveJob**>(mover.sortBuffer.mPtrs);
            if (mover.pComparator != nullptr && mover.sortBuffer.mPtrNum >= 2) SortMoves(ppJobs, mover.sortBuffer.mPtrNum, *mover.pComparator);
            // new blocks: first those placed toward the compaction's end, then the others
            const auto place = [this, &failed](HeapMoveJob& job) {
                const u64 address = Allocate(job.size - job.headerSize, job.alignment, job.headerSize, Search::ByAddress, false);
                job.newAddress = address;
                if (address == 0) {
                    failed = true;
                    return;
                }
                HeapBlock* pTarget = FindBlock(address);
                job.pTarget = pTarget;
                GiveTarget(*pTarget, job);
            };
            const s32 first = mover.sortBuffer.mPtrNum;
            for (s32 i = 0; i < first; ++i) {
                HeapMoveJob& job = *ppJobs[i];
                if ((toward == 1) == (job.alignment >= 0)) place(job);
            }
            const s32 second = mover.sortBuffer.mPtrNum;
            for (s32 i = 0; i < second; ++i) {
                HeapMoveJob& job = *ppJobs[i];
                if ((toward == 1) == (job.alignment < 0)) place(job);
            }
        }
    }
    if (repeating || failed) {
        state.failures = static_cast<u8>((state.failures < 6 ? state.failures : 6) + 1);
        nn::os::ReleaseWriteLock(&m_Lock);
        if (failed) return false;
    } else {
        state.failures = 0;
        nn::os::ReleaseWriteLock(&m_Lock);
    }

    // each copied from the work area to its new block
    for (u32 i = 0; i < static_cast<u32>(mover.jobCount); ++i) {
        HeapMoveJob& job = *mover.GetJob(i);
        if (!NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) continue;
        nn::os::LockMutex(&job.mutex);
        if (NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) {
            job.state = HeapMoveJob::State::FromWork;
            job.lockedState = HeapMoveJob::State::FromWork;
            CopyMoved(job.newAddress, job.workAddress, job.size);
            job.state = HeapMoveJob::State::MovedFromWork;
            nn::os::YieldThread();
        }
        nn::os::UnlockMutex(&job.mutex);
    }
    nn::os::LockMutex(&mover.recordMutex);
    for (u32 i = 0; i < static_cast<u32>(mover.jobCount); ++i) {
        HeapMoveJob& job = *mover.GetJob(i);
        if (!NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) continue;
        nn::os::LockMutex(&job.mutex);
        if (NN_UTIL_HAS_ANY(job.flags, HeapMoveJobFlag::Active)) {
            HeapMoveRecord& record = *job.pRecord;
            record.oldAddress = job.workAddress;
            record.state = 2;
            record.newAddress = job.newAddress;
            SetRecordActive(record, job);
        }
        nn::os::UnlockMutex(&job.mutex);
    }
    mover.movesReady = 1;
    nn::os::UnlockMutex(&mover.recordMutex);
    state.state = HeapCompaction::State::Finish;
    ClearFrames(state);
    return true;
}

bool CompactibleHeap::FinishMoves() {
    HeapCompaction& state = *m_pCompaction;
    if (state.frames < 4) return false;
    HeapMover& mover = *state.pMover;
    if ((mover.movesReady & 1) != 0) return false;
    AcquireWriteLockWaiting();
    if (mover.jobCount != 0) {
        for (s32 i = 0; i != mover.jobCount; ++i) {
            if (NN_UTIL_HAS_ALL(mover.pJobs[i].flags, HeapMoveJobFlag::Active | HeapMoveJobFlag::Locked)) {
                nn::os::ReleaseWriteLock(&m_Lock);
                return false;
            }
        }
        // the jobs let go, the last first (a texture written while it moved from the work area: copied again)
        s32 count = mover.jobCount;
        do {
            --count;
            mover.jobCount = count;
            HeapMoveJob* pJob = mover.GetJob(static_cast<u32>(count));
            if (pJob->newAddress != 0) {
                nn::os::LockMutex(&pJob->mutex);
                if (pJob->newAddress != 0) {
                    const HeapMoveJobFlag flags = pJob->flags;
                    pJob->pRecord = nullptr;
                    if (NN_UTIL_HAS_ANY(flags, HeapMoveJobFlag::Active)) {
                        if (pJob->lockedState == HeapMoveJob::State::MovedFromWork) {
                            pJob->lockedState = HeapMoveJob::State::FromWorkAgain;
                            pJob->state = HeapMoveJob::State::FromWorkAgain;
                            CopyMoved(pJob->newAddress, pJob->workAddress, pJob->size);
                            pJob->state = HeapMoveJob::State::MovedFromWorkAgain;
                        }
                        pJob->pTarget->job = 0;
                    }
                }
                nn::os::UnlockMutex(&pJob->mutex);
                count = mover.jobCount;
            }
        } while (count != 0);
    }
    nn::os::ReleaseWriteLock(&m_Lock);
    state.state = HeapCompaction::State::Idle;
    ClearFrames(state);
    ReleaseHeap(mover, this);
    return true;
}

// ---- the free parts ----

HeapBlock* CompactibleHeap::FindFree(u32 alignment, u64* pUsable, s32 nth) {
    if (pUsable != nullptr) *pUsable = 0;
    if (m_ClassBits == 0) return nullptr;
    constexpr s32 Capacity = 16;
    FreePart parts[Capacity];
    s32 count = 0;
    const u64 mask = static_cast<u32>(alignment - 1);
    u32 wanted = static_cast<u32>(nth);
    u32 row = HighestBitOf(m_ClassBits);
    u32 leading = static_cast<u32>(__builtin_clz(m_SubclassBits[row]));
    for (;;) {
        const u32 column = 31 - leading;
        u64 least = 0;
        count = 0;
        HeapBlock* const pHead = m_pClasses[row][column];
        HeapBlock* p = pHead;
        do {
            const u64 size = p->size;
            if (least < size) {
                const u64 front = ((p->address + mask) & ~mask) - p->address;
                const s64 usable = static_cast<s64>(size - front);
                if (usable >= 0) {
                    if (count == static_cast<s32>(wanted + 1)) {
                        // (as many kept as asked for: the least of them gives way to a larger one)
                        if (parts[0].usable < static_cast<u64>(usable)) {
                            s32 at;
                            if (static_cast<s32>(wanted) == -1) {
                                at = 0;
                            } else if (wanted == 0) {
                                count = 0;
                                at = 0;
                            } else {
                                count = static_cast<s32>(wanted);
                                parts[0] = parts[wanted];
                                SiftDown(parts, count, 0);
                                at = count;
                            }
                            if (at != Capacity) {
                                parts[at] = {p, static_cast<u64>(usable)};
                                ++count;
                                SiftUp(parts, count, at);
                            }
                        }
                        least = parts[0].usable;
                    } else if (count != Capacity) {
                        parts[count] = {p, static_cast<u64>(usable)};
                        ++count;
                        SiftUp(parts, count, count - 1);
                    }
                }
            }
            p = p->At(p->info.links.next);
        } while (p->magic == HeapBlock::Magic::Free && pHead != p);
        if (wanted < static_cast<u32>(count)) {
            if (pUsable != nullptr) *pUsable = parts[0].usable;
            return parts[0].pBlock;
        }
        wanted -= static_cast<u32>(count);
        // the next smaller size class
        u32 below;
        if (leading == 31) {
            if (row == 0) return nullptr;
            --row;
            below = 0xffffffffu;
        } else {
            below = 0xffffffffu >> (leading + 1);
        }
        u32 columns = m_SubclassBits[row] & below;
        if (columns == 0) {
            const u32 rows = m_ClassBits & (0x7fffffffu >> (~row & 0x1f));
            if (rows == 0) return nullptr;
            row = HighestBitOf(rows);
            columns = m_SubclassBits[row];
        }
        leading = static_cast<u32>(__builtin_clz(columns));
    }
}

void CompactibleHeap::WalkTables() {
    if (nn::os::IsWriteLockHeldByCurrentThread(&m_Lock)) {
        WalkTablesLocked();
        return;
    }
    nn::os::AcquireReadLock(&m_Lock);
    WalkTablesLocked();
    nn::os::ReleaseReadLock(&m_Lock);
}

void CompactibleHeap::WalkTablesLocked() {
    if (m_pFreeTable == nullptr || m_pUsedTable == nullptr || m_pFreeTable->bucketBits == 0) return;
    u64 usable = 0;
    FindFree(1, &usable, 0);
    const auto walk = [this](HeapBlockTable& table, bool sorted) {
        if (table.bucketBits == 0) return;
        const u32 bucket = static_cast<u32>(__builtin_ctz(table.bucketBits));
        HeapBlock* p = table.pSlots[bucket][__builtin_ctz(table.slotBits[bucket])];
        do {
            p = FindAbove(table, p->address, sorted, false);
        } while (p != nullptr);
    };
    walk(*m_pFreeTable, NN_UTIL_HAS_ANY(m_Mode, Mode::SortedFree));
    walk(*m_pUsedTable, NN_UTIL_HAS_ANY(m_Mode, Mode::SortedUsed));
}

}  // namespace agl
