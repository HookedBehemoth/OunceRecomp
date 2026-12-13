// The SDK's general heap, on the host: a first-fit list of free blocks, sorted by address and merged when freed.
#include "nn/mem/mem_StandardAllocator.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_MinMax.h"
#include "nn/util/util_BitUtil.h"

#include <cstdint>

namespace nn::mem {

namespace {

constexpr u64 Granule = 0x10;
constexpr u64 MinBlockSize = 0x20;


// Just before what Allocate gives: where its block starts and how large the block is
struct UsedHeader {
    u8* pStart;
    u64 size;
};
static_assert(sizeof(UsedHeader) == Granule);

}  // namespace

struct StandardAllocator::FreeBlock {
    u64 size;
    FreeBlock* pNext;
};

void StandardAllocator::Lock() const {
    while (m_Lock.exchange(1, nn::os::MemoryOrder_Acquire) != 0) {
    }
}

void StandardAllocator::Unlock() const { m_Lock.store(0, nn::os::MemoryOrder_Release); }

void StandardAllocator::Initialize(void* pMemory, size_t size) {
    const u64 begin = nn::util::AlignUp<u64>(reinterpret_cast<uintptr_t>(pMemory), Granule);
    const u64 end = nn::util::AlignDown(reinterpret_cast<uintptr_t>(pMemory) + size, Granule);
    m_pMemory = static_cast<u8*>(pMemory);
    m_Size = size;
    m_pFreeList = nullptr;
    m_AllocCount = 0;
    m_AllocSize = 0;
    m_Hash = 0;
    if (end > begin && end - begin >= MinBlockSize) {
        m_pFreeList = reinterpret_cast<FreeBlock*>(begin);
        m_pFreeList->size = end - begin;
        m_pFreeList->pNext = nullptr;
    }
    m_IsInitialized = 1;
}

void StandardAllocator::Finalize() {
    m_pMemory = nullptr;
    m_Size = 0;
    m_pFreeList = nullptr;
    m_AllocCount = 0;
    m_AllocSize = 0;
    m_Hash = 0;
    m_IsInitialized = 0;
}

void* StandardAllocator::Allocate(size_t size) { return Allocate(size, Granule); }

void* StandardAllocator::Allocate(size_t size, size_t alignment) {
    if (m_IsInitialized == 0) return nullptr;
    alignment = nn::util::Max<size_t>(alignment, Granule);
    if ((alignment & (alignment - 1)) != 0) return nullptr;
    const u64 wanted = nn::util::AlignUp<u64>(nn::util::Max<u64>(size, 1), Granule);
    Lock();
    FreeBlock** ppLink = &m_pFreeList;
    for (FreeBlock* pBlock = m_pFreeList; pBlock != nullptr; ppLink = &pBlock->pNext, pBlock = pBlock->pNext) {
        u8* const pBlockStart = reinterpret_cast<u8*>(pBlock);
        u8* const pBlockEnd = pBlockStart + pBlock->size;
        u8* pUser = reinterpret_cast<u8*>(nn::util::AlignUp<u64>(reinterpret_cast<uintptr_t>(pBlockStart) + Granule, alignment));
        // a gap in front too small to stay free is part of the block
        if (pUser - Granule != pBlockStart && static_cast<u64>(pUser - Granule - pBlockStart) < MinBlockSize) {
            pUser = reinterpret_cast<u8*>(
                nn::util::AlignUp<u64>(reinterpret_cast<uintptr_t>(pBlockStart) + Granule + MinBlockSize, alignment));
        }
        if (pUser + wanted > pBlockEnd) continue;

        FreeBlock* const pNext = pBlock->pNext;
        u8* pStart = pUser - Granule;
        if (pStart != pBlockStart) {
            pBlock->size = static_cast<u64>(pStart - pBlockStart);   // the gap stays in the list
            ppLink = &pBlock->pNext;
        }
        u8* pEnd = pUser + wanted;
        if (static_cast<u64>(pBlockEnd - pEnd) >= MinBlockSize) {
            auto* pRest = reinterpret_cast<FreeBlock*>(pEnd);
            pRest->size = static_cast<u64>(pBlockEnd - pEnd);
            pRest->pNext = pNext;
            *ppLink = pRest;
        } else {
            pEnd = pBlockEnd;
            *ppLink = pNext;
        }
        auto* pHeader = reinterpret_cast<UsedHeader*>(pStart);
        pHeader->pStart = pStart;
        pHeader->size = static_cast<u64>(pEnd - pStart);
        ++m_AllocCount;
        m_AllocSize += pHeader->size;
        m_Hash += reinterpret_cast<uintptr_t>(pUser) ^ pHeader->size;
        Unlock();
        return pUser;
    }
    Unlock();
    return nullptr;
}

void StandardAllocator::InsertFree(u8* pStart, u64 size) {
    FreeBlock* pPrev = nullptr;
    FreeBlock* pNext = m_pFreeList;
    while (pNext != nullptr && reinterpret_cast<u8*>(pNext) < pStart) {
        pPrev = pNext;
        pNext = pNext->pNext;
    }
    auto* pBlock = reinterpret_cast<FreeBlock*>(pStart);
    pBlock->size = size;
    pBlock->pNext = pNext;
    if (pNext != nullptr && pStart + size == reinterpret_cast<u8*>(pNext)) {
        pBlock->size += pNext->size;
        pBlock->pNext = pNext->pNext;
    }
    if (pPrev != nullptr && reinterpret_cast<u8*>(pPrev) + pPrev->size == pStart) {
        pPrev->size += pBlock->size;
        pPrev->pNext = pBlock->pNext;
    } else if (pPrev != nullptr) {
        pPrev->pNext = pBlock;
    } else {
        m_pFreeList = pBlock;
    }
}

void StandardAllocator::Free(void* pPtr) {
    if (pPtr == nullptr || m_IsInitialized == 0) return;
    auto* pUser = static_cast<u8*>(pPtr);
    const UsedHeader header = *reinterpret_cast<const UsedHeader*>(pUser - Granule);
    Lock();
    --m_AllocCount;
    m_AllocSize -= header.size;
    m_Hash -= reinterpret_cast<uintptr_t>(pUser) ^ header.size;
    InsertFree(header.pStart, header.size);
    Unlock();
}

size_t StandardAllocator::GetTotalFreeSize() const {
    Lock();
    u64 total = 0;
    for (const FreeBlock* p = m_pFreeList; p != nullptr; p = p->pNext) total += p->size;
    Unlock();
    return total;
}

size_t StandardAllocator::GetAllocatableSize() const {
    Lock();
    u64 largest = 0;
    for (const FreeBlock* p = m_pFreeList; p != nullptr; p = p->pNext) largest = nn::util::Max(largest, p->size);
    Unlock();
    return largest >= Granule ? largest - Granule : 0;
}

StandardAllocator::HashInfo StandardAllocator::Hash() const {
    Lock();
    const HashInfo info{m_AllocCount, m_AllocSize, m_Hash};
    Unlock();
    return info;
}

void StandardAllocator::Dump() const {}

}  // namespace nn::mem
