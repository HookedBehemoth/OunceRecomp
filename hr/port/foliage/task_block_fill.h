// Verified against cull_task_block_fill 0x80cb2a40..0x80cb30b4, f_80cb30c0 and the stride table 0x83f49260 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit (I): cull_task_block_fill 0x80cb2a40..0x80cb30b4 and its strided member write f_80cb30c0
// 0x80cb30c0..0x80cb3144, between the vegetation parameter id lookups (vegetation_shootleaf_id_lookup 0x80cb20c0,
// vegetation_shootbranch_id_lookup 0x80cb2560) and vegetation_undergrowth_leaf_params 0x80cb56e0. Likely original
// unit: the vegetation manager's block packers.
//
// Caller (C): cull_scene_blocks_init 0x80c62260 (SceneLowPriority), once per unit placement file record (LowTree,
// Ornament), after foliage_unit_placement_file_load.
#pragma once

#include <cstdint>
#include <vector>


#include "port/foliage/types.h"

namespace hr::port::foliage {

/// One member of a block object's member table ([[obj+0x10]], 12-byte entries)
struct BlockMember {
    uint32_t offset = 0;                // +0x04: the member's byte offset in a copy
    uint8_t type = 0;                   // +0x0a: the element type (the stride table's row)
};

/// The block object the fill writes (a 0x90 ring element)
struct TaskBlock {
    GpuBlock block;                                 // vtable, pool +0x30, size +0x40, count +0x48, copies +0x4a
    std::vector<BlockMember> members;               // [[+0x10]]
    uint8_t* data = nullptr;                        // +0x18: the current copy's CPU pointer
    GuestAddr pool_offset = 0;                      // +0x20: the block's offset in its pool
    uint8_t flags_4b = 0;                           // +0x4b: bit 3 picks the stride table's column 3 (else 2)
};

/// A 0x28 list of blocks (+0x10 index, +0x18 count, +0x20 base)
struct TaskBlockList {
    uint32_t index = 0;
    uint32_t count = 0;
    std::vector<TaskBlock> blocks;
};

/// The record's lists after cull_task_block_create (rec +0x1c index, +0x38 count, +0x40 base)
struct TaskBlockSet {
    uint32_t index = 0;
    uint32_t count = 0;
    std::vector<TaskBlockList> lists;
};

/// The element stride table at 0x83f49260 (4 bytes a type; the code reads column 2, or 3 with flags_4b bit 3)
inline constexpr uint8_t kElementStrides[0x50] = {
    0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01,
    0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x03, 0x04, 0x04, 0x04,
    0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x08, 0x08, 0x08, 0x04,
    0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c,
    0x0c, 0x0c, 0x0c, 0x0c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
};

}  // namespace hr::port::foliage
