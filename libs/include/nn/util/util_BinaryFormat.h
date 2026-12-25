#pragma once

#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace nn::util {

struct BinaryBlockHeader {
    u32 signature = 0;
    u32 nextBlockOffset = 0;
    u32 blockSize = 0;
    u32 reserved0c = 0;

    u32 GetBlockSize() const { return blockSize; }
};
static_assert(sizeof(BinaryBlockHeader) == 0x10);

struct RelocationTable {
    struct Section {
        u64 basePtr = 0;
        u32 position = 0;
        u32 size = 0;
        s32 entryIndex = 0;
        s32 entryCount = 0;
    };
    static_assert(sizeof(Section) == 0x18);

    struct Entry {
        u32 position = 0;
        u16 structCount = 0;
        u8 offsetCount = 0;
        u8 paddingCount = 0;
    };
    static_assert(sizeof(Entry) == 0x08);

    u32 signature = 0;
    u32 thisOffset = 0;
    s32 sectionCount = 0;
    u32 reserved0c = 0;

    void Relocate();
};
static_assert(sizeof(RelocationTable) == 0x10);

/// BinaryFileHeader::flags
enum class BinaryFileFlag : u16 {
    None = 0,
    Relocated = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(BinaryFileFlag)

struct BinaryFileHeader {
    u64 signature = 0;
    u32 version = 0;
    u16 byteOrderMark = 0;
    u8 alignment = 0;
    u8 targetAddressSize = 0;
    u32 fileNameOffset = 0;
    BinaryFileFlag flags = BinaryFileFlag::None;
    u16 firstBlockOffset = 0;
    u32 relocationTableOffset = 0;
    u32 fileSize = 0;

    bool IsRelocated() const { return NN_UTIL_HAS_ANY(flags, BinaryFileFlag::Relocated); }
    void SetRelocated(bool relocated) {
        flags = relocated ? (flags | BinaryFileFlag::Relocated) : (flags & ~BinaryFileFlag::Relocated);
    }

    BinaryBlockHeader* GetFirstBlock() {
        return firstBlockOffset != 0
                   ? reinterpret_cast<BinaryBlockHeader*>(reinterpret_cast<u8*>(this) + firstBlockOffset)
                   : nullptr;
    }
    const BinaryBlockHeader* GetFirstBlock() const {
        return firstBlockOffset != 0
                   ? reinterpret_cast<const BinaryBlockHeader*>(reinterpret_cast<const u8*>(this) + firstBlockOffset)
                   : nullptr;
    }

    RelocationTable* GetRelocationTable() {
        return relocationTableOffset != 0
                   ? reinterpret_cast<RelocationTable*>(reinterpret_cast<u8*>(this) + relocationTableOffset)
                   : nullptr;
    }
    const RelocationTable* GetRelocationTable() const {
        return relocationTableOffset != 0
                   ? reinterpret_cast<const RelocationTable*>(reinterpret_cast<const u8*>(this) + relocationTableOffset)
                   : nullptr;
    }
};
static_assert(sizeof(BinaryFileHeader) == 0x20);

inline void RelocationTable::Relocate() {
    auto* const pBase = reinterpret_cast<u8*>(this) - thisOffset;
    auto* const pHeader = reinterpret_cast<BinaryFileHeader*>(pBase);
    if (sectionCount > 0) {
        const auto* pSections = reinterpret_cast<const Section*>(this + 1);
        const auto* pEntries = reinterpret_cast<const Entry*>(pSections + sectionCount);
        for (s32 s = 0; s < sectionCount; ++s) {
            const Section& section = pSections[s];
            const u64 sectionBase =
                section.basePtr != 0 ? (section.basePtr - section.position) : reinterpret_cast<u64>(pBase);
            for (s32 e = 0; e < section.entryCount; ++e) {
                const Entry& entry = pEntries[section.entryIndex + e];
                if (entry.structCount == 0 || entry.offsetCount == 0) continue;
                auto* pTarget = reinterpret_cast<u64*>(pBase + entry.position);
                for (u16 i = 0; i < entry.structCount; ++i) {
                    for (u8 j = 0; j < entry.offsetCount; ++j) {
                        if (*pTarget != 0) *pTarget += sectionBase;
                        ++pTarget;
                    }
                    pTarget += entry.paddingCount;
                }
            }
        }
    }
    pHeader->SetRelocated(true);
}

}  // namespace nn::util
