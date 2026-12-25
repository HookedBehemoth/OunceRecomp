#include "nn/mem/mem_NumberLineAllocator.h"

#include <cstring>
#include <new>

#include "engine/engine_System.h"

namespace nn::mem {

NumberLineAllocator::Range* NumberLineAllocator::RangePool::New() {
    Range* pRange = pSpare;
    if (pRange != nullptr) {
        --spareCount;
        pSpare = pRange->pAfter;
    } else {
        pRange = static_cast<Range*>(CallMalloc(mallocFunc, sizeof(Range), pMallocParam));
        if (pRange == nullptr) return nullptr;
    }
    return new (pRange) Range{};
}

void NumberLineAllocator::RangePool::Delete(Range* pRange) {
    if (spareCount >= SpareMax) {
        CallFree(freeFunc, reinterpret_cast<u8*>(pRange), pFreeParam);
        return;
    }
    pRange->pAfter = pSpare;
    pSpare = pRange;
    ++spareCount;
}

void NumberLineAllocator::Line::LinkFree(Range& range) {
    const u32 length = range.end - range.begin - 1;
    const u32 list = length < LastList ? length : LastList;
    Range& head = lists[list];
    Range* const pFirst = head.pNextInList;
    head.pNextInList = &range;
    range.pPrevInList = &head;
    range.pNextInList = pFirst;
    pFirst->pPrevInList = &range;
    if (length == 0 || pFirst != &head) return;
    // the list was empty: the ones before it in the chain that pass over it lead to it
    for (u32 i = list; i-- > 0;) {
        if (length < nextList[i]) nextList[i] = static_cast<u8>(list);
    }
}

void NumberLineAllocator::Line::UnlinkFree(Range& range) {
    range.pPrevInList->pNextInList = range.pNextInList;
    range.pNextInList->pPrevInList = range.pPrevInList;
    range.pPrevInList = nullptr;
    range.pNextInList = nullptr;
}

void NumberLineAllocator::Line::InsertAfter(Range& range, Range& before) {
    range.pBefore = &before;
    range.pAfter = before.pAfter;
    before.pAfter = &range;
    range.pAfter->pBefore = &range;
}

void NumberLineAllocator::Line::Remove(Range& range) {
    range.pBefore->pAfter = range.pAfter;
    range.pAfter->pBefore = range.pBefore;
    range.pBefore = nullptr;
    range.pAfter = nullptr;
}

void NumberLineAllocator::Line::Coalesce() {
    for (Range* pRange = ends.pAfter; pRange != &ends; pRange = pRange->pAfter) {
        if (pRange->state == RangeState::Outside) {
            while (pRange->pAfter->state == RangeState::Outside) {
                Range& next = *pRange->pAfter;
                Remove(next);
                pRange->end = next.end;
                pool.Delete(&next);
            }
        } else if (pRange->state == RangeState::Free) {
            while (pRange->pAfter->state == RangeState::Free) {
                Range& next = *pRange->pAfter;
                const u32 end = pRange->end;
                pRange->end = next.end;
                UnlinkFree(next);
                Remove(next);
                pool.Delete(&next);
                // (one of more than 256 is in the last list already)
                if (pRange->begin + ListCount > end) {
                    UnlinkFree(*pRange);
                    LinkFree(*pRange);
                }
            }
        }
    }
}

NumberLineAllocator::Line::AddResult NumberLineAllocator::Line::Add(u32 begin, u32 end) {
    Coalesce();
    // (the first that ends past begin; numbers past the line's end are not looked for: the walk would not end)
    Range* pOutside = ends.pAfter;
    while (begin >= pOutside->end) pOutside = pOutside->pAfter;
    if (pOutside->end < end || pOutside->begin > begin || pOutside->state != RangeState::Outside) return AddResult::InUse;

    if (pOutside->begin == begin) {
        if (pOutside->end != end) {
            Range* pRest = pool.New();
            if (pRest == nullptr) return AddResult::OutOfMemory;
            pRest->begin = end;
            pRest->end = pOutside->end;
            pRest->state = RangeState::Outside;
            pOutside->end = end;
            InsertAfter(*pRest, *pOutside);
        }
        pOutside->state = RangeState::Free;
        LinkFree(*pOutside);
        return AddResult::Added;
    }

    Range* pAdded = pool.New();
    if (pAdded == nullptr) return AddResult::OutOfMemory;
    if (pOutside->end != end) {
        Range* pRest = pool.New();
        if (pRest == nullptr) {
            pool.Delete(pAdded);
            return AddResult::OutOfMemory;
        }
        pRest->begin = end;
        pRest->end = pOutside->end;
        pRest->state = RangeState::Outside;
        InsertAfter(*pRest, *pOutside);
    }
    pAdded->begin = begin;
    pAdded->end = end;
    pAdded->state = RangeState::Free;
    pOutside->end = begin;
    InsertAfter(*pAdded, *pOutside);
    LinkFree(*pAdded);
    return AddResult::Added;
}

// mem_number_line_allocator_initialize
void NumberLineAllocator::Initialize(MallocCallback mallocFunc, CallbackParam* pMallocParam, FreeCallback freeFunc,
                                     CallbackParam* pFreeParam) {
    if (m_pNumberLine != nullptr) engine::Fatal("the game aborted: a NumberLineAllocator is initialized twice");
    // (its memory is not looked at, as the SDK does not: null faults)
    auto* pLine = static_cast<Line*>(CallMalloc(mallocFunc, sizeof(Line), pMallocParam));
    pLine->mallocFunc = mallocFunc;
    pLine->pMallocParam = pMallocParam;
    pLine->freeFunc = freeFunc;
    pLine->pFreeParam = pFreeParam;
    std::memset(pLine->reserved0020, 0, sizeof(pLine->reserved0020));
    std::memset(pLine->nextList, LastList, sizeof(pLine->nextList));
    for (Range& head : pLine->lists) {
        head = {};
        head.pPrevInList = &head;
        head.pNextInList = &head;
    }
    pLine->pool = {0, mallocFunc, pMallocParam, freeFunc, pFreeParam, nullptr};
    pLine->ends = {};
    pLine->allocationMode = AllocationMode::NoOption;
    Range* pOutside = pLine->pool.New();
    // (the SDK gives the line's memory back before it aborts)
    if (pOutside == nullptr) engine::Fatal("the game aborted: a NumberLineAllocator got no memory");
    pOutside->end = LineEnd;
    pOutside->state = RangeState::Outside;
    pOutside->pBefore = &pLine->ends;
    pOutside->pAfter = &pLine->ends;
    pLine->ends.pBefore = &pLine->ends;   // (the SDK's own, until a range is put before it)
    pLine->ends.pAfter = pOutside;
    m_FreeFunc = freeFunc;
    m_pFreeParam = pFreeParam;
    m_pNumberLine = pLine;
}

// mem_number_line_allocator_initialize_b
void NumberLineAllocator::Initialize(MallocCallback mallocFunc, CallbackParam* pMallocParam, FreeCallback freeFunc,
                                     CallbackParam* pFreeParam, bool isThreadSafe) {
    m_IsThreadSafe = isThreadSafe;
    Initialize(mallocFunc, pMallocParam, freeFunc, pFreeParam);
}

// mem_number_line_allocator_add_range
bool NumberLineAllocator::AddRange(s32 first, s32 last) {
    if (m_IsThreadSafe) nn::os::LockMutex(&m_Mutex);
    const Line::AddResult result = m_pNumberLine->Add(static_cast<u32>(first), static_cast<u32>(last));
    if (m_IsThreadSafe) nn::os::UnlockMutex(&m_Mutex);
    return result == Line::AddResult::Added;
}

// mem_number_line_allocator_set_allocation_mode
void NumberLineAllocator::SetAllocationMode(AllocationMode allocationMode) {
    if (m_IsThreadSafe) nn::os::LockMutex(&m_Mutex);
    m_pNumberLine->allocationMode = allocationMode;
    if (m_IsThreadSafe) nn::os::UnlockMutex(&m_Mutex);
}

// mem_number_line_allocator_get_total_free_size
s32 NumberLineAllocator::GetTotalFreeSize() const {
    if (m_IsThreadSafe) nn::os::LockMutex(&m_Mutex);
    // (the sizes summed in 32 bits, as the game adds them)
    u32 total = 0;
    u32 list = 0;
    for (;;) {
        const Range* pHead = &m_pNumberLine->lists[list];
        for (const Range* pRange = pHead->pNextInList; pRange != pHead; pRange = pRange->pNextInList) {
            total += pRange->end - pRange->begin;
        }
        if (list == LastList) break;
        list = m_pNumberLine->nextList[list];
    }
    if (m_IsThreadSafe) nn::os::UnlockMutex(&m_Mutex);
    return static_cast<s32>(total);
}

}  // namespace nn::mem
