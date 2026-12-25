#pragma once

#include "agl/agl_DrawContext.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_PtrArray.h"
#include "nn/util/util_EnumFlags.h"

namespace sead {
class Heap;
}
namespace agl {
struct ShaderProgram;
}

namespace gsys {

/// What the GPU wrote for one depth pick (member 0 of an element of the results block)
struct DepthPickRecord {
    u8 reserved00[0x10] = {};
    u64 word = 0;                    // +0x10: handed over with Flag_Word
    f32 depth = 0.0f;                // +0x18: the depth buffer's value at the point
    u8 reserved1c[4] = {};
};
static_assert(sizeof(DepthPickRecord) == 0x20);

/// DepthPickItem::flags
enum class DepthPickItemFlag : u8 {
    None = 0,
    Record = 1u << 0,                // the record is handed over (+0x48)
    Word = 1u << 1,                  // the record's word (+0x18)
    Position = 1u << 2,              // the linear depth (+0x28), then the world position (+0x38)
};
NN_UTIL_ENUM_FLAGS(DepthPickItemFlag)

/// A registered depth pick (its classes are not known, no vtable of the image is named, so nothing checks the slots)
struct GUEST_CLASS() DepthPickItem {
    const void* pVirtuals = nullptr;
    DepthPickItemFlag flags = DepthPickItemFlag::None;  // +0x08
    u8 reserved09[3] = {};
    f32 screenX = 0.0f;              // +0x0c: 0..1
    f32 screenY = 0.0f;              // +0x10: 0..1, down
    u8 reserved14[4] = {};
    sead::ListNode listNode;         // +0x18: in its view's pending list
    u8 reserved28[0xd] = {};
    u8 slots[2] = {};                // +0x35: its element in the results block, by copy
    u8 skip = 0;                     // +0x37: not read while set

    GUEST_VIRTUAL(0x18) void SetWord(u64 word);
    GUEST_VIRTUAL(0x28) void SetDepth(f32 depth);
    GUEST_VIRTUAL(0x38) void SetPosition(const nn::util::Float3& position);
    GUEST_VIRTUAL(0x48) void SetRecord(const DepthPickRecord& record);
};
static_assert(NN_OFFSETOF(DepthPickItem, screenX) == 0x0c);
static_assert(NN_OFFSETOF(DepthPickItem, listNode) == 0x18);
static_assert(NN_OFFSETOF(DepthPickItem, slots) == 0x35);

/// A view's camera as the picks were drawn with it
struct DepthPickCamera {
    f32 inverseView[3][4] = {};      // +0x00: rows
    f32 nearZ = 0.0f;                // +0x30
    f32 farZ = 0.0f;                 // +0x34
    f32 tanHalfFovy = 0.0f;          // +0x38
    f32 aspect = 0.0f;               // +0x3c
};
static_assert(sizeof(DepthPickCamera) == 0x40);

/// A view of a pick object (0x158 bytes, gpu_result_block_b_create): its cameras, the results block the GPU writes, the
/// registered items
struct DepthPickView {
    DepthPickCamera cameras[2];               // +0x000: by copy
    agl::ShaderStorageBlock results;          // +0x080: one element per item and copy
    sead::Buffer<DepthPickItem*> slotItems;   // +0x110: the item of each slot
    sead::OffsetList<DepthPickItem> pending;  // +0x120: linked at the item's +0x18
    sead::PtrArray<DepthPickItem> items;      // +0x138
    u8 unk148[0xd] = {};
    u8 copy = 0;                              // +0x155
    u8 reserved156[2] = {};
};
static_assert(NN_OFFSETOF(DepthPickView, results) == 0x80);
static_assert(NN_OFFSETOF(DepthPickView, slotItems) == 0x110);
static_assert(NN_OFFSETOF(DepthPickView, pending) == 0x120);
static_assert(NN_OFFSETOF(DepthPickView, items) == 0x138);
static_assert(NN_OFFSETOF(DepthPickView, copy) == 0x155);
static_assert(sizeof(DepthPickView) == 0x158);

/// A pick object (f_80ece4a0 makes three: for 4, 0xc0 and 0x80 items; its constructor f_80d336b0 is the game's)
struct DepthPicks {
    const void* pVirtuals = nullptr;
    sead::Buffer<DepthPickView> views;        // +0x08
    const agl::ShaderProgram* pProgram = nullptr;   // +0x18: agl's system program TexturePick
    s32 itemCapacity = 0;                     // +0x20
    s32 slotCount = 0;                        // +0x24: an element per item and copy
    u8 unk28[0x28] = {};                      // +0x28: the mutex (f_80d33650)

    /// The views, each with its slots, its lists and its results block: every element cleared and flushed
    GUEST_REPLACE(gpu_result_block_b_create) void Create(sead::Heap* pHeap, s32 viewCount, s32 itemCapacity);
    /// One item's result of a view, from the copy's element: invalidated, read, handed to the item by its flags
    GUEST_REPLACE(gpu_result_block_b_read) void ReadItem(DepthPickItem& item, u32 view, u32 copy);
};
static_assert(NN_OFFSETOF(DepthPicks, views) == 0x08);
static_assert(NN_OFFSETOF(DepthPicks, pProgram) == 0x18);
static_assert(NN_OFFSETOF(DepthPicks, slotCount) == 0x24);
static_assert(sizeof(DepthPicks) == 0x50);

}  // namespace gsys
