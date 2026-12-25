#pragma once

#include "agl/agl_DrawContext.h"
#include "engine/engine_Boundary.h"
#include "agl/agl_GPUMemBlock.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_Delegate1.h"

namespace agl {

struct TextureSamplerData;

}  // namespace agl

namespace gsys {

struct BakeData;
struct BakeRecordBuffer;

/// A bake data element (bkdat DataElement, bake_data_element_parse): its models' records
struct GUEST_CLASS(vt_bake_data_element) BakeDataElement {
    /// Its textures' count (+0x70)
    GUEST_VIRTUAL(0x10) s32 GetTextureCount() const;
    /// A texture's name (+0x78), the empty one out of range
    GUEST_VIRTUAL(0x18) const char* GetTextureName(s32 index) const;
    /// Its record total (+0x84)
    GUEST_VIRTUAL(0x70) s32 GetRecordCount() const;
    /// bake_records_fill: its records written at *ppCursor, which it moves past them, with the textures' handles;
    /// whether it could
    GUEST_VIRTUAL(0x88) bool FillRecords(u8** ppCursor, const nn::gfx::DescriptorHandle* pHandles, s32 handleCount) const;
};

/// The bake-records manager's second base (at its +0x08): what a slot's ranges reach the buffer by
struct GUEST_CLASS(vt_bake_record_source) BakeRecordSource {
    /// The record buffer (the manager's +0x10)
    GUEST_VIRTUAL(0x0) BakeRecordBuffer* GetBuffer() const;
    /// The sampler of the records' textures (the manager's +0x18)
    GUEST_VIRTUAL(0x8) agl::TextureSamplerData* GetSampler() const;
};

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
    static constexpr s32 HandleCount = 2;

    virtual ~BakeRecordRange() = default;

    /// The element's records into the buffer at the first record, flushed when they all fit (the place, the element
    /// and the textures' handles there); false when it could not, or they did not fill the element's count
    GUEST_REPLACE(probe_storage_records_write) bool WriteRecords(const BakeRecordSource& source) const;
    /// The element's textures requested by name and their handles with the source's sampler made; false when one
    /// could not be (those requested before it given back), when it has them already or has more than HandleCount
    GUEST_REPLACE(bake_records_textures_request) bool RequestTextures(const BakeRecordSource& source);
    /// The first count of the element's textures given back (all of them for 0) and their handles cleared
    GUEST_CALL(bake_records_textures_release) void ReleaseTextures(u32 count);

    const BakeDataElement* pElement = nullptr;   // +0x08
    const BakeRecordBuffer* pBuffer = nullptr;   // +0x10
    nn::gfx::DescriptorHandle handles[HandleCount] = {};   // +0x18: the element's textures'
    s32 firstRecord = 0;                         // +0x28
    u8 isPlaced = 0;                             // +0x2c
    u8 hasHandles = 0;                           // +0x2d: bit 0: bake_records_textures_request made them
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
    u64 reserved08 = 0;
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

/// "NBake": who holds a bake's texture, in the texture's list of holders
__attribute__((weak)) extern const char pBakeTextureHolderName[];

}  // namespace gsys
