#pragma once

#include "nn/types.h"

namespace gsys {

struct PassKeyRecord;     // gsys_PassKeyDraw.h
struct ShapeListRecord;   // gsys_DrawList.h

/// A pass queue of a queue set (0x100 bytes; the records a pass draws, render_job_record's x0)
struct RenderQueue {
    static constexpr u8 Flag_HasKeyTop10 = 1u << 0;   // a record's sort key has top bits 10 (written by the build)
    static constexpr u8 Flag_HasKeyTop00 = 1u << 1;   // a record's sort key has top bits 00 (written by the build)
    static constexpr u8 Flag_KeyBit45 = 1u << 5;      // the sort keys take bit 45 (RecordState_KeyBit45, item bit)

    /// sortMode: 0 .. 4 sort the records by key (all the same heap sort); others leave them
    static constexpr s32 SortMode_Last = 4;

    u8 reserved00[8] = {};
    u8 flags = 0;                                 // +0x08: Flag_*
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
    u8 reserved44[0x100 - 0x44] = {};

    /// The queue's finish once its records are in: each record's sort key (bits 44..47 cleared, bit 45 by
    /// Flag_KeyBit45), the flags' key classes, the masks, then the records' sort by key
    void Finish();
};
static_assert(NN_OFFSETOF(RenderQueue, flags) == 0x08);
static_assert(NN_OFFSETOF(RenderQueue, requiredMask) == 0x10);
static_assert(NN_OFFSETOF(RenderQueue, registeredMask) == 0x1c);
static_assert(NN_OFFSETOF(RenderQueue, ppRecords) == 0x20);
static_assert(NN_OFFSETOF(RenderQueue, recordCount) == 0x2c);
static_assert(NN_OFFSETOF(RenderQueue, pKeyRecords) == 0x38);
static_assert(NN_OFFSETOF(RenderQueue, keyRecordCount) == 0x40);
static_assert(sizeof(RenderQueue) == 0x100);

}  // namespace gsys
