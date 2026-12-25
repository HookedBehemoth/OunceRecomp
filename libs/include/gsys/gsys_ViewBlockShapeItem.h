#pragma once

#include "agl/agl_DrawContext.h"
#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "sead/sead_Buffer.h"

namespace gsys {

/// One of the owner's parts, a block each: whether its block is written
struct ViewBlockPart {
    u8 reserved000[0x140];
    bool enabled;                      // +0x140
};

/// The item's owner as its run-time cast finds it (the type object engine::pViewBlockOwnerType)
struct ViewBlockOwner {
    u8 reserved000[0x2d8];
    ViewBlockPart* const* ppParts;     // +0x2d8: by block
};
static_assert(NN_OFFSETOF(ViewBlockOwner, ppParts) == 0x2d8);

/// The object the item keeps at +0x118 (its class is not known)
struct GUEST_CLASS() ViewBlockOwnerBase {
    /// sead's run-time cast: the object, or null when it is not of the type object's class
    GUEST_VIRTUAL(0x58) ViewBlockOwner* Cast(const void* pType);
};

/// The values of one block, packed (0x54 bytes: the 8-byte ones unaligned)
struct ViewBlockRecord {
    u32 value5;                        // +0x00: member 5
    u8 value6[8];                      // +0x04: member 6
    u8 value7[8];                      // +0x0c: member 7
    u8 value0[0x10];                   // +0x14: member 0
    u8 value3[8];                      // +0x24: member 3
    u8 value1[8];                      // +0x2c: member 1
    u8 value2[8];                      // +0x34: member 2
    u8 value8[2][8];                   // +0x3c: member 8's two elements
    u8 value9[8];                      // +0x4c: member 9
};
static_assert(sizeof(ViewBlockRecord) == 0x54);

/// A view's blocks and their values (by block; a block past the values takes the first)
struct ViewBlockSet {
    sead::Buffer<agl::UniformBlock> blocks;
    sead::Buffer<ViewBlockRecord> records;   // +0x10
};
static_assert(NN_OFFSETOF(ViewBlockSet, records) == 0x10);

/// What the write is given beside the view (its class is not known)
struct ViewBlockContext {
    u8 reserved000[0x28c];
    u32 value4;                        // +0x28c: every block's member 4
};
static_assert(NN_OFFSETOF(ViewBlockContext, value4) == 0x28c);

/// A shape item (0xe90 bytes, made by f_80c4c7f0; four tables of virtual functions name this write, games/oot/labels.txt
/// lists them; its draw at +0x58 as a shape item's) with uniform blocks per view
struct ViewBlockShapeItem {
    u8 reserved000[0x118];
    ViewBlockOwnerBase* pOwner;        // +0x118
    u8 reserved120[0x6d0 - 0x120];
    ViewBlockSet* const* ppViewBlocks; // +0x6d0: by view
    u8 reserved6d8[0xe88 - 0x6d8];
    u32 value10;                       // +0xe88: every block's member 10

    /// Its virtual function +0x130: each of the view's blocks whose part is on gets its eleven members in the current
    /// copy, flushed
    GUEST_REPLACE(shape_item_view_blocks_write) void WriteViewBlocks(s32 view, const ViewBlockContext& context);
};
static_assert(NN_OFFSETOF(ViewBlockShapeItem, pOwner) == 0x118);
static_assert(NN_OFFSETOF(ViewBlockShapeItem, ppViewBlocks) == 0x6d0);
static_assert(NN_OFFSETOF(ViewBlockShapeItem, value10) == 0xe88);

}  // namespace gsys
