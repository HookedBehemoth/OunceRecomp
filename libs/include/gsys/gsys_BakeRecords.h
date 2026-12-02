#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_GPUMemBlock.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_Delegate1.h"

namespace agl {

/// Where a block's memory lies
struct GPUMemSpan {
    u64 offset = 0;                              // +0x00: in the pool
    u32 poolSerial = 0;                          // +0x08
    const detail::MemoryPool* pPool = nullptr;   // +0x10
    const GPUMemBlockBase* pBlock = nullptr;     // +0x18
};
static_assert(sizeof(GPUMemSpan) == 0x20);

/// agl_ssb_set_storage: makes the block's buffer over a span (not ported)
void SetBlockStorage(ShaderStorageBlock& block, const GPUMemSpan& span, u32 size);

}  // namespace agl

namespace gsys {

struct BakeData;

/// The records the shaders read for the baked materials
struct BakeRecordBuffer {
    static constexpr u32 RecordSize = 0x20;

    agl::GPUMemBlockBase memory;         // +0x00
    agl::ShaderStorageBlock block;       // +0x40

    /// The records' CPU address (null without a mapped pool)
    void* GetRecords() const;
    void Allocate(sead::Heap* pHeap, s32 recordCount);
    /// Flushes the first bytes when the pool is CPU-cached
    void Flush(u64 size) const;
};
static_assert(NN_OFFSETOF(BakeRecordBuffer, block) == 0x40);
static_assert(sizeof(BakeRecordBuffer) == 0xd0);

/// A slot's records of one data element
struct BakeRecordRange {
    virtual ~BakeRecordRange() = default;

    const void* pElement = nullptr;              // +0x08
    const BakeRecordBuffer* pBuffer = nullptr;   // +0x10
    u64 unk18 = 0;
    u64 unk20 = 0;
    s32 firstRecord = 0;                         // +0x28
    u8 isPlaced = 0;                             // +0x2c
    u8 unk2d = 0;
};
static_assert(NN_OFFSETOF(BakeRecordRange, firstRecord) == 0x28);
static_assert(sizeof(BakeRecordRange) == 0x30);

/// The place of one loaded bake data's records
struct BakeRecordSlot {
    static constexpr s32 ElementCount = 2;

    virtual ~BakeRecordSlot() = default;

    BakeRecordRange ranges[ElementCount];        // +0x08
    const BakeData* pData = nullptr;             // +0x68: null: free
    s32 index = -1;                              // +0x70
};
static_assert(NN_OFFSETOF(BakeRecordSlot, pData) == 0x68);
static_assert(sizeof(BakeRecordSlot) == 0x78);

struct BakeRecordConfig {
    sead::Heap* pHeap = nullptr;   // +0x00
    u64 unk08 = 0;
    s32 slotCount = 0;             // +0x10
    s32 recordsPerSlot = 0;        // +0x14: of one data element
    u32 elementCount = 0;          // +0x18: at most 2
};
static_assert(NN_OFFSETOF(BakeRecordConfig, elementCount) == 0x18);

/// The bake records' manager (it has two vtables)
struct BakeRecordManager {
    u64 engineVtables[2] = {};             // +0x000
    BakeRecordBuffer* pBuffer = nullptr;   // +0x010
    u8 reserved018[0xf8] = {};
    sead::Buffer<BakeRecordSlot*> slots;   // +0x110
    s32 recordsPerSlot = 0;                // +0x120
    s32 recordsPerElement = 0;             // +0x124: of all slots
    s32 slotCount = 0;                     // +0x128
    s32 elementCount = 0;                  // +0x12c

    /// storage_block_create: the zeroed buffer and the slots; false (and nothing kept) when the buffer has no mapped
    /// memory or the slots no room
    bool Initialize(const BakeRecordConfig& config);
    void Finalize();   // f_83b12590
    /// bake_records_first_index (the buffer's first record belongs to no slot)
    s32 GetFirstRecord(s32 slot, s32 element) const { return recordsPerSlot * slot + recordsPerElement * element + 1; }
};
static_assert(NN_OFFSETOF(BakeRecordManager, slots) == 0x110);
static_assert(NN_OFFSETOF(BakeRecordManager, elementCount) == 0x12c);

}  // namespace gsys
