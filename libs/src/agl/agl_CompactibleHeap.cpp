// aglTextureDataMgr::CompactibleHeap, the texture heap: its making (texheap_compactible_create, f_80f6de20, f_80f6db80),
// its virtual functions (f_80dc9e40, f_8079a100, f_83498650, f_80dc9dc0, f_80f6e000, f_83538ab0, f_80799ce0, f_80696390),
// its blocks' size classes and address tables (f_80f6e460, f_83498950, f_83498a50, f_8079b0d0, f_83498700, f_8079ac40,
// f_83498c00), and the texture manager's calls into it (texheap_block_lock, f_807999d0, texheap_mark_evictable,
// texheap_owner_tag, texheap_describe, f_807980e0, f_80797fe0, f_83538560)
#include "agl/agl_CompactibleHeap.h"

#include <cstdint>
#include <cstring>

#include "agl/agl_TextureData.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

namespace {

constexpr u64 ClassMinSize = 0x20;
constexpr s64 MinSplit = 5;            // a rest smaller than this stays with the allocation
constexpr u64 HeadMoverExtra = 0x818;  // the compaction's state after the heap
constexpr u64 RecordAreaExtra = 3 * sizeof(HeapBlock) + 2 * sizeof(HeapBlockTable);

struct SizeClass {
    u32 first;
    u32 second;
};

/// The size class of a free block: its highest bit's place less 5, and the five bits below it
SizeClass ClassOf(u64 size) {
    if (size < ClassMinSize) return {0, 0};
    const u32 leading = static_cast<u32>(__builtin_clzll(size));
    const u32 first = 0x3a - leading;
    return {first, static_cast<u32>((size ^ (u64{1} << (63 - leading))) >> first)};
}

s32 Units(const HeapBlock* pFrom, const HeapBlock* pTo) {
    return static_cast<s32>((reinterpret_cast<intptr_t>(pTo) - reinterpret_cast<intptr_t>(pFrom)) >> 3);
}
/// (a link to no record: 0)
s32 UnitsOrNone(const HeapBlock* pFrom, const HeapBlock* pTo) { return pTo != nullptr ? Units(pFrom, pTo) : 0; }

u32 LowestBit(u32 bits) { return static_cast<u32>(__builtin_ctz(bits)); }
u32 HighestBit(u32 bits) { return 31 - static_cast<u32>(__builtin_clz(bits)); }

HeapBlock* PoolNext(const HeapBlock& record) {
    HeapBlock* pNext;
    std::memcpy(&pNext, reinterpret_cast<const u8*>(&record), sizeof(HeapBlock*));
    return pNext;
}
void SetPoolNext(HeapBlock& record, HeapBlock* pNext) { std::memcpy(reinterpret_cast<u8*>(&record), &pNext, sizeof(HeapBlock*)); }

/// The block of a ring (by the address tables' links) with the highest address at or below the address
HeapBlock* Highest(HeapBlock* pStart, u64 address) {
    HeapBlock* pBest = nullptr;
    s64 best = INT64_MIN;
    HeapBlock* p = pStart;
    do {
        s64 kept = best;
        if (p->address <= address) {
            const s64 distance = static_cast<s64>(p->address - address);
            if (best < distance) pBest = p;
            if (best <= distance) kept = distance;
            if (best < distance && distance >= 0) break;
        }
        p = p->At(p->tablePrev);
        best = kept;
    } while (p != pStart);
    return pBest;
}

/// The block of a ring with the lowest address at or above the address
HeapBlock* Lowest(HeapBlock* pStart, u64 address) {
    HeapBlock* pBest = nullptr;
    s64 best = INT64_MAX;
    HeapBlock* p = pStart;
    do {
        s64 kept = best;
        if (address <= p->address) {
            const s64 distance = static_cast<s64>(p->address - address);
            if (distance < best) pBest = p;
            if (distance <= best) kept = distance;
            if (distance < best && distance < 1) break;
        }
        p = p->At(p->tableNext);
        best = kept;
    } while (p != pStart);
    return pBest;
}

/// The heap's (none for the texture heap: its table's first function)
void OnFree(u64 address, u64 size) {
    (void)address;
    (void)size;
}

}  // namespace

// ---- the mover's jobs, as the heap's calls look at them ----

HeapMoveJob* HeapMover::FindWorkJob(u64 address) {
    for (s32 i = 0; i != jobCount; ++i) {
        HeapMoveJob& job = pJobs[i];
        if ((job.flags & HeapMoveJob::Flag_Active) != 0 && address == job.workAddress) return GetJob(static_cast<u32>(i));
    }
    return nullptr;
}

// ---- making ----

u64 CompactibleHeap::CalcRecordAreaSize(s32 blockCount, u8 mode, bool hasMover) {
    const u64 object = hasMover && mode != Mode_NoTables ? ObjectSize + HeadMoverExtra : ObjectSize;
    return static_cast<u64>(static_cast<s64>(blockCount) * static_cast<s64>(sizeof(HeapBlock))) + RecordAreaExtra + object;
}

CompactibleHeap* CompactibleHeap::Create(const char* const* ppName, u8* pPlace, u64 recordAreaSize, u64 start, u64 size, u8 mode,
                                         HeapMover* pMover, bool isGpuOnly) {
    const u64 compaction = nn::util::AlignUp(reinterpret_cast<u64>(pPlace) + ObjectSize, 8);
    u64 objectSize = compaction - reinterpret_cast<u64>(pPlace) + sizeof(HeapCompaction);
    if (pMover == nullptr || mode == Mode_NoTables) objectSize = ObjectSize;
    auto* pHeap = reinterpret_cast<CompactibleHeap*>(pPlace);
    pHeap->Construct(objectSize, pPlace, recordAreaSize, start, size, mode, isGpuOnly);
    pHeap->m_pCompaction = nullptr;
    pHeap->m_pVirtuals = s_CompactibleHeapVirtuals;
    pHeap->m_pName = *ppName;
    nn::os::AcquireWriteLock(&pHeap->m_Lock);
    if (pMover != nullptr && pHeap->m_Mode != Mode_NoTables) {
        auto* pState = reinterpret_cast<HeapCompaction*>(compaction);
        std::memset(reinterpret_cast<u8*>(pState) + sizeof(HeapMover*), 0, sizeof(HeapCompaction) - sizeof(HeapMover*));
        pHeap->m_pCompaction = pState;
        pState->pMover = pMover;
        pState->state = HeapCompaction::State_Idle;
        pState->direction = 1;
        pState->failures = 0;
        pState->modeAndFlag = 0;
        pState->frames = 0;
        pState->historyIndex = 0;
    }
    nn::os::ReleaseWriteLock(&pHeap->m_Lock);
    return pHeap;
}

void CompactibleHeap::Construct(u64 objectSize, u8* pBase, u64 recordAreaSize, u64 start, u64 size, u8 mode, bool isGpuOnly) {
    m_pVirtuals = s_HeapBaseVirtuals;
    nn::os::InitializeReaderWriterLock(&m_Lock);
    m_Mode = Mode_NoTables;
    m_SizeBits = 0;
    m_ClassBits = 0;
    std::memset(m_SubclassBits, 0, sizeof(m_SubclassBits));
    std::memset(m_pClasses, 0, sizeof(m_pClasses));
    m_pFreeTable = m_pUsedTable = nullptr;
    m_pFirst = m_pHead = m_pTail = nullptr;
    m_FreeSize = 0;
    m_RecordCount = 0;
    m_IsInitialized = false;
    m_pFreeRecords = nullptr;
    m_pRecordArray = nullptr;
    m_RecordCapacity = 0;
    m_IsGpuOnly = isGpuOnly;
    m_Start = start;
    m_Records.prev = m_Records.next = &m_Records;
    m_Size = nn::util::AlignDown(size, 8);
    nn::os::AcquireWriteLock(&m_Lock);
    u64 end = reinterpret_cast<u64>(pBase) + objectSize;
    m_Mode = mode;
    if (mode != Mode_NoTables) {
        const u64 tables = nn::util::AlignUp(end, 8);
        auto* pFree = reinterpret_cast<HeapBlockTable*>(tables);
        std::memset(static_cast<void*>(pFree), 0, sizeof(HeapBlockTable) * 2);
        m_pFreeTable = pFree;
        m_pUsedTable = pFree + 1;
        end = tables + sizeof(HeapBlockTable) * 2;
    }
    const u64 records = nn::util::AlignUp(end, 8);
    if (records != 0) {
        const s64 count = static_cast<s64>(reinterpret_cast<u64>(pBase) + recordAreaSize - records) / static_cast<s64>(sizeof(HeapBlock));
        if (static_cast<s32>(count) > 0) {
            auto* pRecords = reinterpret_cast<HeapBlock*>(records);
            m_pFreeRecords = pRecords;
            for (s32 i = 0; i + 1 < static_cast<s32>(count); ++i) SetPoolNext(pRecords[i], &pRecords[i + 1]);
            SetPoolNext(pRecords[static_cast<s32>(count) - 1], nullptr);
            m_pRecordArray = pRecords;
            m_RecordCapacity = static_cast<s32>(count);
        }
    }
    m_FreeSize = 0;
    m_SizeBits = static_cast<u8>(64 - __builtin_clzll(m_Size));
    m_IsInitialized = true;
    // (the base's reset: its history is none)
    ResetBlocks(false);
    nn::os::ReleaseWriteLock(&m_Lock);
}

// ---- its records ----

HeapBlock* CompactibleHeap::NewRecord() {
    HeapBlock* pRecord = m_pFreeRecords;
    m_pFreeRecords = PoolNext(*pRecord);
    std::memset(static_cast<void*>(pRecord), 0, sizeof(HeapBlock));
    pRecord->link.insertBefore(m_Records);
    ++m_RecordCount;
    return pRecord;
}

void CompactibleHeap::InsertAfter(HeapBlock& block, HeapBlock& record) {
    HeapBlock* pNext = block.GetNext();
    block.next = Units(&block, &record);
    record.next = UnitsOrNone(&record, pNext);
    record.prev = Units(&record, &block);
    pNext->prev = Units(pNext, &record);
}

void CompactibleHeap::InsertInClass(HeapBlock& block) {
    const SizeClass place = ClassOf(block.size);
    HeapBlock*& pHead = m_pClasses[place.first][place.second];
    if (pHead == nullptr) {
        block.info.links = {0, 0};
        pHead = &block;
        m_SubclassBits[place.first] |= 1u << (place.second & 0x1f);
        m_ClassBits |= 1u << (place.first & 0x1f);
        return;
    }
    HeapBlock* pLast = pHead->At(pHead->info.links.prev);
    pLast->info.links.next = Units(pLast, &block);
    block.info.links.next = Units(&block, pHead);
    block.info.links.prev = UnitsOrNone(&block, pLast);
    pHead->info.links.prev = Units(pHead, &block);
    pHead = &block;
}

void CompactibleHeap::RemoveFromClass(HeapBlock& block) {
    HeapBlock* pNext = nullptr;
    if (block.info.links.next != 0) {
        pNext = block.At(block.info.links.next);
        HeapBlock* pPrev = block.At(block.info.links.prev);
        pPrev->info.links.next = UnitsOrNone(pPrev, pNext);
        pNext->info.links.prev = UnitsOrNone(pNext, pPrev);
    }
    block.info.links = {0, 0};
    const SizeClass place = ClassOf(block.size);
    HeapBlock*& pHead = m_pClasses[place.first][place.second];
    if (pHead != &block) return;
    pHead = pNext;
    if (pNext != nullptr) return;
    m_SubclassBits[place.first] &= ~(1u << (place.second & 0x1f));
    if (m_SubclassBits[place.first] == 0) m_ClassBits &= ~(1u << (place.first & 0x1f));
}

void CompactibleHeap::InsertInTable(HeapBlock& block) {
    if (m_Mode == Mode_NoTables) return;
    const u64 address = block.address;
    const u64 offset = address - m_pHead->address;
    const u32 bucket = static_cast<u32>(offset >> ((m_SizeBits - 5) & 0x3f)) & 0x1f;
    const u32 slot = static_cast<u32>(offset >> ((m_SizeBits - 10) & 0x3f)) & 0x1f;
    HeapBlockTable& table = block.magic == HeapBlock::Magic_Used ? *m_pUsedTable : *m_pFreeTable;
    HeapBlock*& pHead = table.pSlots[bucket][slot];
    if (pHead == nullptr) {
        block.tableNext = block.tablePrev = 0;
        pHead = &block;
        table.slotBits[bucket] |= 1u << slot;
        table.bucketBits |= 1u << bucket;
        return;
    }
    const u8 kind = block.magic == HeapBlock::Magic_Free ? Mode_SortedFree : Mode_SortedUsed;
    HeapBlock* pAfter = pHead->At(pHead->tablePrev);
    if ((kind & m_Mode) != 0) {
        // (by address: after the last one below it)
        HeapBlock* p = pAfter;
        do {
            if (p->address < address) break;
            p = p->At(p->tablePrev);
        } while (p != pAfter);
        pAfter = p;
        if (address < pHead->address) pHead = &block;
    }
    HeapBlock* pBefore = pAfter->At(pAfter->tableNext);
    pAfter->tableNext = Units(pAfter, &block);
    block.tableNext = UnitsOrNone(&block, pBefore);
    block.tablePrev = UnitsOrNone(&block, pAfter);
    pBefore->tablePrev = Units(pBefore, &block);
}

void CompactibleHeap::RemoveFromTable(HeapBlock& block) {
    if (m_Mode == Mode_NoTables) return;
    HeapBlock* pNext = nullptr;
    if (block.tableNext != 0) {
        pNext = block.At(block.tableNext);
        HeapBlock* pPrev = block.At(block.tablePrev);
        pPrev->tableNext = UnitsOrNone(pPrev, pNext);
        pNext->tablePrev = UnitsOrNone(pNext, pPrev);
    }
    block.tableNext = block.tablePrev = 0;
    const u64 offset = block.address - m_pHead->address;
    const u32 bucket = static_cast<u32>(offset >> ((m_SizeBits - 5) & 0x3f)) & 0x1f;
    const u32 slot = static_cast<u32>(offset >> ((m_SizeBits - 10) & 0x3f)) & 0x1f;
    HeapBlockTable& table = block.magic == HeapBlock::Magic_Used ? *m_pUsedTable : *m_pFreeTable;
    HeapBlock*& pHead = table.pSlots[bucket][slot];
    if (pHead != &block) return;
    pHead = pNext;
    if (pNext != nullptr) return;
    table.slotBits[bucket] &= ~(1u << slot);
    if (table.slotBits[bucket] == 0) table.bucketBits &= ~(1u << bucket);
}

HeapBlock* CompactibleHeap::FindBelow(HeapBlockTable& table, u64 address, bool sorted, bool ownSlot) {
    const u64 offset = address - m_pHead->address;
    u32 bucket = static_cast<u32>(offset >> ((m_SizeBits - 5) & 0x3f)) & 0x1f;
    u32 slot = static_cast<u32>(offset >> ((m_SizeBits - 10) & 0x3f)) & 0x1f;
    if (ownSlot) {
        if (HeapBlock* pHead = table.pSlots[bucket][slot]) {
            HeapBlock* pLast = pHead->At(pHead->tablePrev);
            if (sorted) {
                HeapBlock* p = pLast;
                do {
                    if (p->address <= address) return p;
                    p = p->At(p->tablePrev);
                } while (p != pLast);
            } else if (HeapBlock* pBest = Highest(pLast, address)) {
                return pBest;
            }
        }
    }
    // the slots below it
    if (slot == 0) {
        if (bucket == 0) return nullptr;
        --bucket;
        slot = 31;
    } else {
        --slot;
    }
    u32 slots = (0xffffffffu >> (~slot & 0x1f)) & table.slotBits[bucket];
    if (slots == 0) {
        const u32 buckets = table.bucketBits & (0x7fffffffu >> (~bucket & 0x1f));
        if (buckets == 0) return nullptr;
        bucket = HighestBit(buckets);
        slots = table.slotBits[bucket];
    }
    HeapBlock* pHead = table.pSlots[bucket][HighestBit(slots)];
    if (sorted) return pHead->At(pHead->tablePrev);
    if (pHead == nullptr) return nullptr;
    return Highest(pHead->At(pHead->tablePrev), address);
}

HeapBlock* CompactibleHeap::FindAbove(HeapBlockTable& table, u64 address, bool sorted, bool ownSlot) {
    const u64 offset = address - m_pHead->address;
    u32 bucket = static_cast<u32>(offset >> ((m_SizeBits - 5) & 0x3f)) & 0x1f;
    u32 slot = static_cast<u32>(offset >> ((m_SizeBits - 10) & 0x3f)) & 0x1f;
    if (ownSlot) {
        if (HeapBlock* pHead = table.pSlots[bucket][slot]) {
            if (sorted) {
                HeapBlock* p = pHead;
                do {
                    if (address <= p->address) return p;
                    p = p->At(p->tableNext);
                } while (p != pHead);
            } else if (HeapBlock* pBest = Lowest(pHead, address)) {
                return pBest;
            }
        }
    }
    // the slots above it
    if (slot == 31) {
        if (bucket == 31) return nullptr;
        ++bucket;
        slot = 0;
    } else {
        ++slot;
    }
    u32 slots = table.slotBits[bucket] & (0xffffffffu << slot);
    if (slots == 0) {
        const u32 buckets = table.bucketBits & (0xfffffffeu << bucket);
        if (buckets == 0) return nullptr;
        bucket = LowestBit(buckets);
        slots = table.slotBits[bucket];
    }
    HeapBlock* pHead = table.pSlots[bucket][LowestBit(slots)];
    if (sorted) return pHead;
    if (pHead == nullptr) return nullptr;
    return Lowest(pHead, address);
}

HeapBlock* CompactibleHeap::FindIn(HeapBlockTable& table, bool sorted, u64 address) {
    const u64 offset = address - m_pHead->address;
    u32 bucket = static_cast<u32>(offset >> ((m_SizeBits - 5) & 0x3f)) & 0x1f;
    u32 slot = static_cast<u32>(offset >> ((m_SizeBits - 10) & 0x3f)) & 0x1f;
    HeapBlock* pFound = nullptr;
    if (HeapBlock* pHead = table.pSlots[bucket][slot]) {
        HeapBlock* pLast = pHead->At(pHead->tablePrev);
        if (sorted) {
            HeapBlock* p = pLast;
            do {
                if (p->address <= address) {
                    pFound = p;
                    break;
                }
                p = p->At(p->tablePrev);
            } while (p != pLast);
        } else {
            pFound = Highest(pLast, address);
        }
    }
    if (pFound == nullptr) {
        // the last block of the slots below it
        if (slot == 0) {
            if (bucket == 0) return nullptr;
            --bucket;
            slot = 31;
        } else {
            --slot;
        }
        u32 slots = (0xffffffffu >> (~slot & 0x1f)) & table.slotBits[bucket];
        if (slots == 0) {
            const u32 buckets = table.bucketBits & (0x7fffffffu >> (~bucket & 0x1f));
            if (buckets == 0) return nullptr;
            bucket = HighestBit(buckets);
            slots = table.slotBits[bucket];
        }
        HeapBlock* pHead = table.pSlots[bucket][HighestBit(slots)];
        if (sorted) {
            pFound = pHead->At(pHead->tablePrev);
        } else {
            if (pHead == nullptr) return nullptr;
            pFound = Highest(pHead->At(pHead->tablePrev), address);
        }
        if (pFound == nullptr) return nullptr;
    }
    if (pFound->Contains(address)) return pFound;
    HeapBlock* pAbove = FindAbove(table, pFound->At(pFound->next)->address, sorted, true);
    if (pAbove != nullptr && pAbove->Contains(address)) return pAbove;
    return nullptr;
}

HeapBlock* CompactibleHeap::FindBlock(u64 address) {
    if (address < m_pHead->address || m_pTail->address <= address) return nullptr;
    if (m_Mode == Mode_NoTables) {
        HeapBlock* p = m_pFirst;
        do {
            if (p->Contains(address)) return p;
            p = p->GetNext();
        } while (m_pTail != p);
        return nullptr;
    }
    if (HeapBlock* pUsed = FindIn(*m_pUsedTable, (m_Mode >> 1 & 1) != 0, address)) return pUsed;
    return FindIn(*m_pFreeTable, (m_Mode & 1) != 0, address);
}

HeapBlock* CompactibleHeap::FindFromEnd(u64 size, u32 alignment, u32 headerSize, s64* pOffset) {
    HeapBlockTable& table = *m_pFreeTable;
    if (table.bucketBits != 0) {
        const bool sorted = (m_Mode & 1) != 0;
        const u32 bucket = HighestBit(table.bucketBits);
        HeapBlock* pHead = table.pSlots[bucket][HighestBit(table.slotBits[bucket])];
        HeapBlock* pLast = pHead->At(pHead->tablePrev);
        const u64 mask = ~static_cast<u64>(alignment - 1);
        do {
            HeapBlock* p = pLast;
            do {
                const s64 room = static_cast<s64>(p->size - size);
                if (room >= 0) {
                    const s64 place = static_cast<s64>(((static_cast<u64>(room) + p->address) & mask) - p->address);
                    const s64 offset = static_cast<s64>(headerSize) - place;
                    if (offset <= 0) {
                        *pOffset = offset;
                        return p;
                    }
                }
                p = p->At(p->tablePrev);
            } while (pLast != p);
            pLast = FindBelow(*m_pFreeTable, pLast->address, sorted, false);
        } while (pLast != nullptr);
    }
    *pOffset = 0;
    return nullptr;
}

// ---- its virtual functions ----

void CompactibleHeap::Destroy() {
    m_pVirtuals = s_HeapBaseVirtuals;
    nn::os::FinalizeReaderWriterLock(&m_Lock);
}

HeapBlock* CompactibleHeap::TakeBlock(HeapBlock& block, u64 size, s64 offset, u32 alignment, u16 headerSize, bool locked) {
    const u64 blockSize = block.size;
    if (!block.IsUsed()) RemoveFromClass(block);
    RemoveFromTable(block);
    block.magic = HeapBlock::Magic_Free;
    block.info.links = {0, 0};
    block.tableNext = block.tablePrev = 0;
    HeapBlock* pUsed = &block;
    HeapBlock* pRest = nullptr;
    s64 tailPad;
    u64 headPad;
    if (offset < 0) {
        // (placed at the end: the front stays free)
        headPad = static_cast<u64>(-offset);
        if (static_cast<u64>(offset) > static_cast<u64>(-MinSplit) || m_RecordCapacity <= m_RecordCount) {
            tailPad = offset - static_cast<s64>(size + headerSize) + static_cast<s64>(blockSize);
        } else {
            pRest = NewRecord();
            pRest->magic = HeapBlock::Magic_Free;
            pRest->info.links = {0, 0};
            pRest->tableNext = pRest->tablePrev = 0;
            InsertAfter(block, *pRest);
            block.size = headPad;
            pRest->size = blockSize + static_cast<u64>(offset);
            tailPad = static_cast<s64>(blockSize + static_cast<u64>(offset)) - static_cast<s64>(size + headerSize);
            pRest->address = block.address - static_cast<u64>(offset);
            headPad = 0;
            pUsed = pRest;
        }
    } else {
        const u64 used = nn::util::AlignUp(size, 8) + static_cast<u64>(offset) + headerSize;
        const s64 rest = static_cast<s64>(blockSize - used);
        headPad = static_cast<u64>(offset);
        if (rest < MinSplit || m_RecordCapacity <= m_RecordCount) {
            tailPad = rest;
        } else {
            pRest = NewRecord();
            pRest->magic = HeapBlock::Magic_Free;
            pRest->info.links = {0, 0};
            pRest->tableNext = pRest->tablePrev = 0;
            InsertAfter(block, *pRest);
            block.size = used;
            pRest->size = static_cast<u64>(rest);
            tailPad = 0;
            pRest->address = block.address + used;
        }
    }
    pUsed->magic = HeapBlock::Magic_Used;
    pUsed->info.use.headerSize = headerSize;
    pUsed->info.use.tailPad = static_cast<u16>(tailPad);
    pUsed->job = 0;
    pUsed->info.use.owner = 0;
    pUsed->headPad = static_cast<u16>(headPad);
    const u32 leading = alignment != 0 ? static_cast<u32>(__builtin_clz(alignment)) : 32;
    pUsed->flags = static_cast<u8>(((pUsed->flags & HeapBlock::Flag_Evictable) | (locked ? HeapBlock::Flag_Locked : 0) |
                                    static_cast<u8>(~leading << HeapBlock::AlignmentShift)) -
                                   0x10);
    if (pRest != nullptr) {
        if (!pRest->IsUsed()) InsertInClass(*pRest);
        InsertInTable(*pRest);
    }
    if (!block.IsUsed()) InsertInClass(block);
    InsertInTable(block);
    m_FreeSize -= pUsed->size;
    return pUsed;
}

void CompactibleHeap::ReleaseRecord(HeapBlock& block) {
    block.magic = HeapBlock::Magic_Released;
    HeapBlock* pPrev = block.GetPrev();
    HeapBlock* pNext = block.GetNext();
    block.At(block.prev)->next = UnitsOrNone(pPrev, pNext);
    block.At(block.next)->prev = UnitsOrNone(pNext, pPrev);
    pPrev->size += block.size;
    block.link.unlink();
    --m_RecordCount;
    SetPoolNext(block, m_pFreeRecords);
    m_pFreeRecords = &block;
}

void CompactibleHeap::Finalize() {
    nn::os::AcquireWriteLock(&m_Lock);
    if (m_pCompaction != nullptr) m_pCompaction = nullptr;
    nn::os::ReleaseWriteLock(&m_Lock);
    nn::os::AcquireWriteLock(&m_Lock);
    if (m_pFreeTable != nullptr) m_pFreeTable = nullptr;
    if (m_pUsedTable != nullptr) m_pUsedTable = nullptr;
    m_IsInitialized = false;
    nn::os::ReleaseWriteLock(&m_Lock);
    Destroy();
}

void CompactibleHeap::Reset() { ResetBlocks(true); }

void CompactibleHeap::ResetBlocks(bool resetHistory) {
    nn::os::AcquireWriteLock(&m_Lock);
    std::memset(m_pClasses, 0, sizeof(m_pClasses));
    m_ClassBits = 0;
    std::memset(m_SubclassBits, 0, sizeof(m_SubclassBits));
    if (m_Mode != Mode_NoTables) {
        for (HeapBlockTable* pTable : {m_pFreeTable, m_pUsedTable}) {
            pTable->bucketBits = 0;
            std::memset(pTable->slotBits, 0, sizeof(pTable->slotBits));
            std::memset(pTable->pSlots, 0, sizeof(pTable->pSlots));
        }
    }
    // every record back to the pool
    sead::ListNode* pNode = m_Records.next;
    while (pNode != &m_Records) {
        sead::ListNode* pNextNode = pNode->next;
        pNode->unlink();
        --m_RecordCount;
        auto* pRecord = reinterpret_cast<HeapBlock*>(reinterpret_cast<u8*>(pNode) - NN_OFFSETOF(HeapBlock, link));
        SetPoolNext(*pRecord, m_pFreeRecords);
        m_pFreeRecords = pRecord;
        pNode = pNextNode;
    }
    // the bounds, and one free block between them
    m_pHead = m_RecordCount < m_RecordCapacity ? NewRecord() : nullptr;
    m_pTail = m_RecordCount < m_RecordCapacity ? NewRecord() : nullptr;
    HeapBlock* pFirst = NewRecord();
    m_pFirst = pFirst;
    pFirst->info.links = {0, 0};
    pFirst->tableNext = pFirst->tablePrev = 0;
    pFirst->magic = HeapBlock::Magic_Free;
    m_pHead->magic = HeapBlock::Magic_Used;
    m_pHead->address = m_Start;
    m_pHead->size = 0;
    m_pHead->headPad = 0;
    m_pTail->magic = HeapBlock::Magic_Used;
    m_pTail->address = m_Size + m_Start;
    m_pTail->size = 0;
    m_pTail->headPad = 0;
    m_pFirst->address = m_Start;
    m_pFirst->size = m_Size;
    m_pHead->prev = UnitsOrNone(m_pHead, m_pTail);
    m_pHead->next = UnitsOrNone(m_pHead, m_pFirst);
    m_pFirst->prev = UnitsOrNone(m_pFirst, m_pHead);
    m_pFirst->next = UnitsOrNone(m_pFirst, m_pTail);
    m_pTail->prev = UnitsOrNone(m_pTail, m_pFirst);
    m_pTail->next = UnitsOrNone(m_pTail, m_pHead);
    if (!m_pFirst->IsUsed()) InsertInClass(*m_pFirst);
    InsertInTable(*m_pFirst);
    m_FreeSize = m_pFirst->size;
    if (resetHistory) ResetHistory();
    nn::os::ReleaseWriteLock(&m_Lock);
}

void CompactibleHeap::ResetHistory() {
    if (m_pCompaction == nullptr) return;
    nn::os::MutexType& mutex = m_pCompaction->pMover->mutex;
    nn::os::LockMutex(&mutex);
    std::memset(m_pCompaction->history, 0, sizeof(m_pCompaction->history));
    m_pCompaction->historyIndex = 0;
    nn::os::UnlockMutex(&mutex);
}

u64 CompactibleHeap::Allocate(u64 size, s32 alignment, u32 headerSize, s32 search, bool locked) {
    nn::os::AcquireWriteLock(&m_Lock);
    const u32 magnitude = alignment < 0 ? static_cast<u32>(-alignment) : static_cast<u32>(alignment);
    s32 align = magnitude < 8 ? (alignment < 0 ? -8 : 8) : alignment;
    HeapBlock* pFound = nullptr;
    s64 offset = 0;
    if (search == Search_BySize) {
        // the size classes from the size's up: the first block it fits in
        const u32 bytes = align < 0 ? static_cast<u32>(-align) : static_cast<u32>(align);
        const u64 step = static_cast<u64>(bytes - 1);
        const SizeClass start = ClassOf(size);
        u32 first = start.first;
        u32 second = start.second;
        for (;;) {
            u32 row;
            for (;;) {
                u32 columns = m_SubclassBits[first] & (0xffffffffu << (second & 0x1f));
                if (columns == 0) {
                    const u32 rows = (0xfffffffeu << (first & 0x1f)) & m_ClassBits;
                    if (rows == 0) goto none;
                    row = LowestBit(rows);
                    columns = m_SubclassBits[row];
                } else {
                    row = first;
                }
                const u32 column = LowestBit(columns);
                HeapBlock* pHead = m_pClasses[row][column];
                HeapBlock* p = pHead;
                do {
                    const u64 place = ((step + headerSize + p->address) & ~step) - p->address;
                    if (static_cast<s64>(place + size) <= static_cast<s64>(p->size)) {
                        pFound = p;
                        offset = static_cast<s64>(place - headerSize);
                        align = static_cast<s32>(bytes);
                        goto take;
                    }
                    p = p->At(p->info.links.next);
                } while (p->magic == HeapBlock::Magic_Free && pHead != p);
                second = column + 1;
                first = row;
                if (column >= 31) break;
            }
            second = 0;
            first = row + 1;
            if (row >= 0x1d) break;
        }
    } else if (search == Search_ByAddress) {
        if (align < 1) {
            align = -align;
            pFound = FindFromEnd(size, static_cast<u32>(align), headerSize, &offset);
            if (pFound != nullptr) goto take;
        } else {
            // the free blocks by address, from the lowest
            HeapBlockTable& table = *m_pFreeTable;
            const u32 buckets = table.bucketBits;
            if (buckets != 0) {
                const bool sorted = (m_Mode & Mode_SortedFree) != 0;
                const u32 firstBucket = LowestBit(buckets);
                HeapBlock* pStart = table.pSlots[firstBucket][LowestBit(table.slotBits[firstBucket])];
                const u64 step = static_cast<u64>(static_cast<u32>(align - 1)) + headerSize;
                const u64 mask = ~static_cast<u64>(static_cast<u32>(align - 1));
                for (;;) {
                    HeapBlock* p = pStart;
                    do {
                        if (size <= p->size) {
                            const u64 place = ((p->address + step) & mask) - p->address;
                            if (place + size <= p->size) {
                                pFound = p;
                                offset = static_cast<s64>(place - headerSize);
                                goto take;
                            }
                        }
                        p = p->At(p->tableNext);
                    } while (pStart != p);
                    // the next slot's
                    const u64 at = pStart->address;
                    const u64 from = at - m_pHead->address;
                    u32 bucket = static_cast<u32>(from >> ((m_SizeBits - 5) & 0x3f)) & 0x1f;
                    u32 slot = static_cast<u32>(from >> ((m_SizeBits - 10) & 0x3f)) & 0x1f;
                    if (slot == 31) {
                        if (bucket == 31) break;
                        ++bucket;
                        slot = 0;
                    } else {
                        ++slot;
                    }
                    u32 slots = table.slotBits[bucket] & (0xffffffffu << slot);
                    if (slots == 0) {
                        const u32 above = (0xfffffffeu << bucket) & buckets;
                        if (above == 0) break;
                        bucket = LowestBit(above);
                        slots = table.slotBits[bucket];
                    }
                    HeapBlock* pNextHead = table.pSlots[bucket][LowestBit(slots)];
                    if (sorted) {
                        pStart = pNextHead;
                    } else {
                        if (pNextHead == nullptr) break;
                        pStart = Lowest(pNextHead, at);
                    }
                    if (pStart == nullptr) break;
                }
            }
        }
    }
none:
    nn::os::ReleaseWriteLock(&m_Lock);
    return 0;
take:
    HeapBlock* pUsed = TakeBlock(*pFound, size, offset, static_cast<u32>(align), static_cast<u16>(headerSize), locked);
    const u64 address = pUsed->address + pUsed->headPad;
    nn::os::ReleaseWriteLock(&m_Lock);
    return address;
}

namespace {

/// The move's record told it is over
void DetachRecord(HeapMoveJob& job) {
    if (job.pRecord == nullptr) return;
    job.pRecord->flags &= static_cast<u8>(~HeapMoveRecord::Flag_Active);
    job.pRecord->pJob = nullptr;
    job.pRecord = nullptr;
}

}  // namespace

void CompactibleHeap::Free(u64 address) {
    nn::os::AcquireWriteLock(&m_Lock);
    // (the move's blocks freed: its source and target)
    const auto freeMoveBlocks = [this](HeapMoveJob& job) {
        HeapBlock* pSource = job.pSource;
        HeapBlock* pTarget = job.pTarget;
        if (pSource == pTarget) {
            job.pSource = nullptr;
        } else if (pSource != nullptr) {
            const u64 size = pSource->size;
            m_FreeSize += size;
            FreeBlock(*pSource);
            OnFree(pSource->address, size);
            pTarget = job.pTarget;
            job.pSource = nullptr;
        }
        if (pTarget != nullptr) {
            const u64 size = pTarget->size;
            m_FreeSize += size;
            FreeBlock(*pTarget);
            OnFree(pTarget->address, size);
            job.pTarget = nullptr;
        }
    };
    if (address < m_pHead->address || m_pTail->address <= address) {
        // an allocation that moves: its copy in the work area
        if (HeapMoveJob* pJob = GetMover().FindWorkJob(address)) {
            nn::os::LockMutex(&pJob->mutex);
            pJob->flags = static_cast<u8>((pJob->flags & ~HeapMoveJob::Flag_Active) | HeapMoveJob::Flag_Freed);
            freeMoveBlocks(*pJob);
            pJob->newAddress = 0;
            DetachRecord(*pJob);
            nn::os::UnlockMutex(&pJob->mutex);
        }
        nn::os::ReleaseWriteLock(&m_Lock);
        return;
    }
    HeapBlock* pBlock = FindBlock(address);
    if ((pBlock->flags & HeapBlock::Flag_Unk3) == 0 && pBlock->job != 0) {
        const u8 index = pBlock->job;
        HeapMoveJob* pJob = GetMover().GetJob(index - 1u);
        nn::os::LockMutex(&pJob->mutex);
        if (index == pBlock->job) {
            // (it moves: the move is stopped, its blocks freed)
            pJob->flags = static_cast<u8>((pJob->flags & ~HeapMoveJob::Flag_Active) | HeapMoveJob::Flag_Freed);
            DetachRecord(*pJob);
            freeMoveBlocks(*pJob);
            pJob->newAddress = 0;
            nn::os::UnlockMutex(&pJob->mutex);
            nn::os::ReleaseWriteLock(&m_Lock);
            return;
        }
        nn::os::UnlockMutex(&pJob->mutex);
    }
    const u64 size = pBlock->size;
    m_FreeSize += size;
    FreeBlock(*pBlock);
    OnFree(pBlock->address, size);
    nn::os::ReleaseWriteLock(&m_Lock);
}

HeapBlock* CompactibleHeap::FreeBlock(HeapBlock& block) {
    HeapBlock* pBlock = &block;
    if (!pBlock->IsUsed()) RemoveFromClass(*pBlock);
    RemoveFromTable(*pBlock);
    pBlock->magic = HeapBlock::Magic_Free;
    pBlock->info.links = {0, 0};
    pBlock->tableNext = pBlock->tablePrev = 0;
    // joined with a free block before it, and one after it
    HeapBlock* pPrev = pBlock->At(pBlock->prev);
    if (pPrev->IsFree()) {
        HeapBlock* pJoined = pBlock->GetPrev();
        RemoveFromClass(*pPrev);
        RemoveFromTable(*pPrev);
        ReleaseRecord(*pBlock);
        pBlock = pJoined;
    }
    HeapBlock* pNext = pBlock->At(pBlock->next);
    if (pNext->IsFree()) {
        RemoveFromClass(*pNext);
        RemoveFromTable(*pNext);
        ReleaseRecord(*pNext);
    }
    if (!pBlock->IsUsed()) InsertInClass(*pBlock);
    InsertInTable(*pBlock);
    return pBlock;
}

// ---- the texture manager's calls ----

nn::os::ReaderWriterLockType* CompactibleHeap::LockToRead() {
    if (nn::os::IsWriteLockHeldByCurrentThread(&m_Lock)) return nullptr;
    nn::os::AcquireReadLock(&m_Lock);
    return &m_Lock;
}

namespace {

void Unlock(nn::os::ReaderWriterLockType* pRead) {
    if (pRead != nullptr) nn::os::ReleaseReadLock(pRead);
}

u8 WithBit(u8 bits, u8 bit, bool on) { return static_cast<u8>((bits & ~bit) | (on ? bit : 0)); }

}  // namespace

s32 CompactibleHeap::CountFreeBlocks() {
    nn::os::ReaderWriterLockType* pRead = LockToRead();
    s32 count = 0;
    HeapBlock* p = m_pFirst;
    do {
        HeapBlock* pNext = p->GetNext();
        if (p->IsFree()) ++count;
        p = pNext;
    } while (m_pTail != p);
    Unlock(pRead);
    return count;
}

bool CompactibleHeap::IsLocked(u64 address) {
    nn::os::ReaderWriterLockType* pRead = LockToRead();
    bool locked = false;
    if (address < m_pHead->address || m_pTail->address <= address) {
        if (HeapMoveJob* pJob = GetMover().FindWorkJob(address)) {
            nn::os::LockMutex(&pJob->mutex);
            locked = (pJob->flags & HeapMoveJob::Flag_Locked) != 0;
            nn::os::UnlockMutex(&pJob->mutex);
        }
    } else {
        locked = (FindBlock(address)->flags & HeapBlock::Flag_Locked) != 0;
    }
    Unlock(pRead);
    return locked;
}

void CompactibleHeap::SetLocked(u64 address, bool locked) {
    nn::os::ReaderWriterLockType* pRead = LockToRead();
    if (address < m_pHead->address || m_pTail->address <= address) {
        if (HeapMoveJob* pJob = GetMover().FindWorkJob(address)) {
            nn::os::LockMutex(&pJob->mutex);
            pJob->flags = WithBit(pJob->flags, HeapMoveJob::Flag_Locked, locked);
            if (locked) pJob->lockedState = pJob->state;
            if (pJob->pTarget != nullptr) pJob->pTarget->flags = WithBit(pJob->pTarget->flags, HeapBlock::Flag_Locked, locked);
            nn::os::UnlockMutex(&pJob->mutex);
        }
    } else {
        HeapBlock* pBlock = FindBlock(address);
        const u8 index = pBlock->job;
        if (index != 0) {
            HeapMoveJob* pJob = GetMover().GetJob(index - 1u);
            nn::os::LockMutex(&pJob->mutex);
            if (index == pBlock->job) {
                pJob->flags = WithBit(pJob->flags, HeapMoveJob::Flag_Locked, locked);
                if (locked) pJob->lockedState = pJob->state;
            }
            if (pJob->pTarget != nullptr) pJob->pTarget->flags = WithBit(pJob->pTarget->flags, HeapBlock::Flag_Locked, locked);
            nn::os::UnlockMutex(&pJob->mutex);
        }
        pBlock->flags = WithBit(pBlock->flags, HeapBlock::Flag_Locked, locked);
    }
    Unlock(pRead);
}

void CompactibleHeap::SetEvictable(u64 address, bool evictable) {
    nn::os::ReaderWriterLockType* pRead = LockToRead();
    if (address < m_pHead->address || m_pTail->address <= address) {
        if (HeapMoveJob* pJob = GetMover().FindWorkJob(address)) {
            nn::os::LockMutex(&pJob->mutex);
            pJob->flags = WithBit(pJob->flags, HeapMoveJob::Flag_Evictable, evictable);
            if (pJob->pTarget != nullptr) pJob->pTarget->flags = WithBit(pJob->pTarget->flags, HeapBlock::Flag_Evictable, evictable);
            nn::os::UnlockMutex(&pJob->mutex);
        }
    } else {
        HeapBlock* pBlock = FindBlock(address);
        const u8 index = pBlock->job;
        if (index != 0) {
            HeapMoveJob* pJob = GetMover().GetJob(index - 1u);
            nn::os::LockMutex(&pJob->mutex);
            if (index == pBlock->job) pJob->flags = WithBit(pJob->flags, HeapMoveJob::Flag_Evictable, evictable);
            if (pJob->pTarget != nullptr) pJob->pTarget->flags = WithBit(pJob->pTarget->flags, HeapBlock::Flag_Evictable, evictable);
            nn::os::UnlockMutex(&pJob->mutex);
        }
        pBlock->flags = WithBit(pBlock->flags, HeapBlock::Flag_Evictable, evictable);
    }
    Unlock(pRead);
}

void CompactibleHeap::SetOwner(u64 address, u32 owner) {
    nn::os::ReaderWriterLockType* pRead = LockToRead();
    if (address < m_pHead->address || m_pTail->address <= address) {
        if (HeapMoveJob* pJob = GetMover().FindWorkJob(address)) {
            nn::os::LockMutex(&pJob->mutex);
            pJob->owner = owner;
            if (pJob->pTarget != nullptr) pJob->pTarget->info.use.owner = owner;
            if (pJob->pRecord != nullptr) pJob->pRecord->owner = owner;
            nn::os::UnlockMutex(&pJob->mutex);
        }
    } else {
        HeapBlock* pBlock = FindBlock(address);
        const u8 index = pBlock->job;
        if (index != 0) {
            HeapMoveJob* pJob = GetMover().GetJob(index - 1u);
            nn::os::LockMutex(&pJob->mutex);
            if (index == pBlock->job) pJob->owner = owner;
            if (pJob->pTarget != nullptr) pJob->pTarget->info.use.owner = owner;
            if (pJob->pRecord != nullptr) pJob->pRecord->owner = owner;
            nn::os::UnlockMutex(&pJob->mutex);
        }
        pBlock->info.use.owner = owner;
    }
    Unlock(pRead);
}

bool CompactibleHeap::Describe(TextureMemory& memory, u64 address) {
    nn::os::ReaderWriterLockType* pRead = LockToRead();
    memory.pAddress = reinterpret_cast<void*>(address);
    memory.heapAndFlags = reinterpret_cast<u64>(this);
    bool found = false;
    if (address < m_pHead->address || m_pTail->address <= address) {
        if (HeapMoveJob* pJob = GetMover().FindWorkJob(address)) {
            nn::os::LockMutex(&pJob->mutex);
            memory.owner = pJob->owner;
            memory.size = static_cast<u32>(pJob->size);
            if ((pJob->flags & HeapMoveJob::Flag_Locked) != 0) memory.heapAndFlags |= TextureMemory::Flag_Locked;
            if ((pJob->flags & HeapMoveJob::Flag_Evictable) != 0) memory.heapAndFlags |= TextureMemory::Flag_Evictable;
            if ((pJob->flags & HeapMoveJob::Flag_Unk3) != 0) memory.heapAndFlags |= TextureMemory::Flag_Unk2;
            nn::os::UnlockMutex(&pJob->mutex);
            found = true;
        }
    } else if (HeapBlock* pBlock = FindBlock(address)) {
        memory.owner = pBlock->info.use.owner;
        memory.size = static_cast<u32>(pBlock->size) - (static_cast<u32>(pBlock->headPad) + pBlock->info.use.tailPad);
        if ((pBlock->flags & HeapBlock::Flag_Locked) != 0) memory.heapAndFlags |= TextureMemory::Flag_Locked;
        if ((pBlock->flags & HeapBlock::Flag_Evictable) != 0) memory.heapAndFlags |= TextureMemory::Flag_Evictable;
        if ((pBlock->flags & HeapBlock::Flag_Unk2) != 0) memory.heapAndFlags |= TextureMemory::Flag_Unk2;
        found = true;
    }
    Unlock(pRead);
    return found;
}

bool CompactibleHeap::LockMove(u64 address) {
    nn::os::ReaderWriterLockType* pRead = LockToRead();
    bool held = true;
    if (address < m_pHead->address || m_pTail->address <= address) {
        HeapMover& mover = GetMover();
        const s32 count = mover.jobCount;
        for (s32 i = 0; i != count; ++i) {
            HeapMoveJob& job = mover.pJobs[i];
            if ((job.flags & HeapMoveJob::Flag_Active) != 0 && address == job.workAddress) {
                nn::os::LockMutex(&job.mutex);
                break;
            }
        }
    } else {
        HeapBlock* pBlock = FindBlock(address);
        if (pBlock->job == 0) {
            held = false;
        } else {
            nn::os::LockMutex(&GetMover().pJobs[pBlock->job - 1].mutex);
        }
    }
    Unlock(pRead);
    return held;
}

void CompactibleHeap::UnlockMove(u64 address) {
    nn::os::ReaderWriterLockType* pRead = LockToRead();
    if (address < m_pHead->address || m_pTail->address <= address) {
        HeapMover& mover = GetMover();
        const s32 count = mover.jobCount;
        for (s32 i = 0; i != count; ++i) {
            HeapMoveJob& job = mover.pJobs[i];
            if ((job.flags & HeapMoveJob::Flag_Active) != 0 && address == job.workAddress) {
                nn::os::UnlockMutex(&job.mutex);
                break;
            }
        }
    } else {
        HeapBlock* pBlock = FindBlock(address);
        nn::os::UnlockMutex(&GetMover().pJobs[static_cast<s32>(pBlock->job) - 1].mutex);
    }
    Unlock(pRead);
}

}  // namespace agl
