#pragma once

#include "agl/agl_DrawContext.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// What the GPU wrote for one depth pick (member 0 of an element of the results block)
struct DepthPickRecord {
    u8 reserved00[0x10] = {};
    u64 word = 0;                    // +0x10: handed over with Flag_Word
    f32 depth = 0.0f;                // +0x18: the depth buffer's value at the point
    u8 reserved1c[4] = {};
};
static_assert(sizeof(DepthPickRecord) == 0x20);

/// A registered depth pick (its classes are not known, no vtable of the image is named, so nothing checks the slots)
struct GUEST_CLASS() DepthPickItem {
    static constexpr u8 Flag_Record = 1u << 0;     // the record is handed over (+0x48)
    static constexpr u8 Flag_Word = 1u << 1;       // the record's word (+0x18)
    static constexpr u8 Flag_Position = 1u << 2;   // the linear depth (+0x28), then the world position (+0x38)

    const void* pVirtuals = nullptr;
    u8 flags = 0;                    // +0x08: Flag_*
    u8 reserved09[3] = {};
    f32 screenX = 0.0f;              // +0x0c: 0..1
    f32 screenY = 0.0f;              // +0x10: 0..1, down
    u8 reserved14[0x21] = {};
    u8 slots[2] = {};                // +0x35: its element in the results block, by copy
    u8 skip = 0;                     // +0x37: not read while set

    GUEST_VIRTUAL(0x18) void SetWord(u64 word);
    GUEST_VIRTUAL(0x28) void SetDepth(f32 depth);
    GUEST_VIRTUAL(0x38) void SetPosition(const nn::util::Float3& position);
    GUEST_VIRTUAL(0x48) void SetRecord(const DepthPickRecord& record);
};
static_assert(NN_OFFSETOF(DepthPickItem, screenX) == 0x0c);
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
    agl::ShaderStorageBlock results;          // +0x080
    u8 reserved110[0x158 - 0x110] = {};       // the items' list and the copy byte (+0x155)
};
static_assert(NN_OFFSETOF(DepthPickView, results) == 0x80);
static_assert(sizeof(DepthPickView) == 0x158);

/// A pick object (f_80ece4a0 makes three)
struct DepthPicks {
    u8 reserved00[8] = {};
    u32 viewCount = 0;                        // +0x08
    u8 reserved0c[4] = {};
    DepthPickView* pViews = nullptr;          // +0x10

    /// One item's result of a view, from the copy's element: invalidated, read, handed to the item by its flags
    GUEST_REPLACE(gpu_result_block_b_read) void ReadItem(DepthPickItem& item, u32 view, u32 copy);
};
static_assert(NN_OFFSETOF(DepthPicks, pViews) == 0x10);

}  // namespace gsys
