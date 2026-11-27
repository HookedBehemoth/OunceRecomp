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

#include "port/foliage/param_id_lookup.h"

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

/// The calls the fill leaves to the integration
struct TaskBlockHooks {
    virtual ~TaskBlockHooks() = default;
    /// f_8080c610(handle); f_80383bc0(handle, 0); f_801b13c0(handle) & 1; f_801b1520(handle) and the cast with
    /// g_84ca2ac8; then [res+8]: the file's bytes, or null (0x80cb2a8c..0x80cb2adc)
    virtual const uint8_t* placement_file(GuestAddr handle) = 0;
    /// f_801b4090(handle) (0x80cb2efc)
    virtual void placement_file_release(GuestAddr handle) = 0;
    /// cull_task_block_create 0x80c5da90(rec, pool_arg, n, s_words, b_bytes): the record's lists afterwards
    virtual TaskBlockSet& task_block_create(GuestAddr rec, GuestAddr pool_arg, uint32_t n, uint32_t s_words,
                                            uint32_t b_bytes) = 0;
    /// The maps vegetation_shootbranch_id_lookup 0x80cb2560 (mgr+0x820) / vegetation_shootleaf_id_lookup 0x80cb20c0
    /// (mgr+0x880) search (G; the lookup is ported: param_id_lookup.h)
    virtual const ParamIdMap& shoot_branch_map() = 0;
    virtual const ParamIdMap& shoot_leaf_map() = 0;
    /// A block's alignment vfunc +0x28 when not kSsbAlignmentGet
    virtual uint32_t block_alignment(const GpuBlock& block) = 0;
    /// nvnMemoryPoolGetFlags([g_84cad820]) / nvnMemoryPoolFlushMappedRange([g_84cadbd0])
    virtual uint32_t memory_pool_flags(GuestAddr pool) = 0;
    virtual void memory_pool_flush(GuestAddr pool, uint64_t offset, uint64_t size) = 0;
    /// ubo_object_flush 0x80c583d0(block, 0)
    virtual void block_flush(const TaskBlock& block, uint32_t arg) = 0;
};

/// The element stride table at 0x83f49260 (4 bytes a type; the code reads column 2, or 3 with flags_4b bit 3)
inline constexpr uint8_t kElementStrides[0x50] = {
    0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01,
    0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x03, 0x04, 0x04, 0x04,
    0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x08, 0x08, 0x08, 0x04,
    0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c,
    0x0c, 0x0c, 0x0c, 0x0c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
};

/// f_80cb30c0 (block, data, member, src, first, count): `count` words from src into the member's elements from
/// `first`, memcpy when count == 1 or the stride is 1, else word by word at the stride
void block_member_words_write(const TaskBlock& block, uint8_t* data, int32_t member, const uint32_t* src,
                              int32_t first, int32_t count);

/// cull_task_block_fill 0x80cb2a40 (rec, handle, pool_arg). For an enabled unit record whose placement file is loaded,
/// creates the record's block for n units and fills its current copy: m1 the version flag, m0 n, m5 the kinds'
/// parameter ids (max(0, id) by name), m6 the 0x40-byte records and, for version >= 2, m7 n words, m8 the s words, m9
/// the b bytes (as words); flushes the copy and sets the record's filled bit. Without a file, an empty block (m0 0).
void cull_task_block_fill(UnitRecord& rec, GuestAddr rec_address, GuestAddr handle, GuestAddr pool_arg,
                          GuestAddr manager, TaskBlockHooks& hooks);

}  // namespace hr::port::foliage
