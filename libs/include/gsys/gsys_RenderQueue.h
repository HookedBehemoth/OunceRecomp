#pragma once

#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

struct PassKeyRecord;     // gsys_PassKeyDraw.h
struct ShapeListRecord;   // gsys_DrawList.h

/// RenderQueue::flags
enum class RenderQueueFlag : u8 {
    None = 0,
    HasKeyTop10 = 1u << 0,   // a record's sort key has top bits 10 (written by the build)
    HasKeyTop00 = 1u << 1,   // a record's sort key has top bits 00 (written by the build)
    KeyBit45 = 1u << 5,   // the sort keys take bit 45 (RecordState_KeyBit45, item bit)
};
NN_UTIL_ENUM_FLAGS(RenderQueueFlag)

/// A pass queue of a queue set (0x100 bytes; the records a pass draws, gsys::RecordRenderJob's x0)
struct RenderQueue {
    /// sortMode: 0 .. 4 sort the records by key (all the same heap sort); others leave them
    static constexpr s32 SortMode_Last = 4;

    u8 reserved00[8] = {};
    RenderQueueFlag flags = RenderQueueFlag::None;  // +0x08
    u8 itemBit = 0;                               // +0x09: the ShapeListItem::unk28 bit that keeps bit 45 off
    u8 reserved0a[2] = {};
    s32 sortMode = 0;                             // +0x0c: from the pipeline's sortModes
    u32 requiredMask = 0;                         // +0x10: jobs only for a key whose item mask is inside it
    u32 presentMask = 0;                          // +0x14: the records' masks, or'ed
    u32 itemBits = 0;                             // +0x18: the records' items' unk10, or'ed
    u32 registeredMask = 0;                       // +0x1c: the registered keys' item masks
    ShapeListRecord** ppRecords = nullptr;        // +0x20
    s32 capacity = 0;                             // +0x28
    s32 recordCount = 0;                          // +0x2c
    u32 keyRecordCapacity = 0;                    // +0x30
    u32 reserved34 = 0;
    PassKeyRecord* pKeyRecords = nullptr;         // +0x38: the pass keys' recorded jobs
    s32 keyRecordCount = 0;                       // +0x40
    u32 reserved44 = 0;
    u8 keyMutex[0x20] = {};                       // +0x48: of the key records
    u8 reserved68[0x100 - 0x68] = {};

    /// The queue's finish once its records are in: each record's sort key (bits 44..47 cleared, bit 45 by
    /// RenderQueueFlag::KeyBit45), the flags' key classes, the masks, then the records' sort by key
    void Finish();
    /// No records, no keys, every key allowed
    void Clear() {
        recordCount = 0;
        requiredMask = 0xffffffff;
        presentMask = 0;
        itemBits = 0;
        registeredMask = 0;
        keyRecordCount = 0;
    }
};
static_assert(NN_OFFSETOF(RenderQueue, flags) == 0x08);
static_assert(NN_OFFSETOF(RenderQueue, requiredMask) == 0x10);
static_assert(NN_OFFSETOF(RenderQueue, registeredMask) == 0x1c);
static_assert(NN_OFFSETOF(RenderQueue, ppRecords) == 0x20);
static_assert(NN_OFFSETOF(RenderQueue, recordCount) == 0x2c);
static_assert(NN_OFFSETOF(RenderQueue, pKeyRecords) == 0x38);
static_assert(NN_OFFSETOF(RenderQueue, keyRecordCount) == 0x40);
static_assert(NN_OFFSETOF(RenderQueue, keyMutex) == 0x48);
static_assert(sizeof(RenderQueue) == 0x100);

/// A material group of a view: the records of one material group id (8 bytes)
struct MaterialGroup {
    f32 depth = 0.0f;   // +0x0: the largest view distance (the model view's unk60 + the sphere's radius)
    u16 minKey = 0;     // +0x4: the smallest sort key >> 48
    u16 index = 0;      // +0x6: the group's index (the records' subIndex)
};
static_assert(sizeof(MaterialGroup) == 8);

/// A view's material groups over two of its queues (0x38 bytes)
struct MaterialGroupList {
    u8 reserved00[8] = {};
    RenderQueue* pFirst = nullptr;                // +0x08
    RenderQueue* pSecond = nullptr;               // +0x10
    s32 count = 0;                                // +0x18
    s32 capacity = 0;                             // +0x1c: of ppList
    MaterialGroup** ppList = nullptr;             // +0x20: the groups, sorted by depth then minKey
    u32 entryLimit = 0;                           // +0x28: an index at or past it uses entry 0
    u8 reserved2c[4] = {};
    MaterialGroup* pEntries = nullptr;            // +0x30

    /// The groups of the two queues' records (each record's subIndex its group's index, in first-seen order; the
    /// group's depth the largest, minKey the smallest over its records), then the list's sort
    void Build(u16 viewBlockIndex);
};
static_assert(NN_OFFSETOF(MaterialGroupList, pFirst) == 0x08);
static_assert(NN_OFFSETOF(MaterialGroupList, count) == 0x18);
static_assert(NN_OFFSETOF(MaterialGroupList, ppList) == 0x20);
static_assert(NN_OFFSETOF(MaterialGroupList, entryLimit) == 0x28);
static_assert(NN_OFFSETOF(MaterialGroupList, pEntries) == 0x30);
static_assert(sizeof(MaterialGroupList) == 0x38);

}  // namespace gsys
