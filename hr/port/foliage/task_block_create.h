// Verified against cull_task_block_create 0x80c5da90..0x80c5e628, f_803616d0 0x803616d0..0x803619f0 and ubo_object_init
// 0x80c5f080..0x80c5f14c by line on 2026-11-27: 1 deviation fixed (hook order). ubo_object_init: capacity = the member
// count, count 0, size 0, +0x4b |= 1
//
// cull_task_block_create(rec, alloc, n, s_words, b_bytes) (from cull_task_block_fill and cull_gpu_object_b_create):
//   - when [rec+0x14] > 0, f_80a31030(rec) first (the old lists' release; not reproduced: the port builds anew);
//   - [rec+0x1c] = 0; s = max(s_words, 1) and b = max(b_bytes, 1) as signed; mode = [rec+0x10]: 0 makes two lists,
//     n = 0x400 and s = b = 1, else one list with n as given;
//   - [rec+0x18] = lists; header blocks [rec+0x30] (count [rec+0x28]) and lists [rec+0x40] (count [rec+0x38], 0x28
//     each): per list +8 = (+8 & ~3) | 1, +0xc copies 1, +0x10 current 0, +0x18 1 block, +0x20 the block;
//   - the block (0x90, +0x48 word 0x08010001: element count 1, copies 1, +0x4b 8; ubo_object_init with 10 members:
//     +0x4b becomes 9) gets the ten members below, then ubo_object_pool_alloc(block, alloc, 1, 1) (a hook);
//   - per list f_803616d0: m0 = 0, m1 = 0, m2 = 0x200, m3 = n, m4[0] = s, m4[1] = b, and when mode == 0 m5[i] = i
//     (i < 0x200), each at the member's offset plus i * stride * 4; then the block's flush (a hook);
//   - before f_803616d0, the header block (one member: type 0x14, count 1, 2 words at offset 0; size 0x40) is
//     pool-allocated; after it, its word pair 0 is the list block's GPU address (+0x80), then it is flushed; when
//     mode == 0 [rec+0x1c] flips per list. (stur xzr at 0x80c5dad4 also zeroes [rec+0x20], not modelled.)
//
// The ten members (count, words per element, type) with the offset rule: a member of words-per-element w aligns the
// running size to w * 4 when its type is 2 (w is 1 with +0x4b bit 3, else 4; the header's single 0x14 member aligns
// to 8, the others to 4), the size grows by count * w * 4, and after the last member the size aligns to 0x40:
//   m0..m3 (1, 1, 2), m4 (4, w, 2), m5 (0x200, w, 2), m6 (n, 0x10, 0x14), m7 (round4(n), w, 2), m8 (round4(s), w,
//   2), m9 (round4((b + 3) >> 2), w, 2); round4(x) = ((x - 1) & ~3) + 4 (32-bit).
// Not reproduced: the allocations (the heap / allocator a1), the vfunc +0x140 calls, the mutexes.
#pragma once

#include <cstdint>
#include <vector>

#include "port/foliage/task_block_fill.h"

namespace hr::port::foliage {

struct TaskBlockCreateHooks {
    virtual ~TaskBlockCreateHooks() = default;
    /// ubo_object_pool_alloc 0x80c5... (block, alloc, 1, 1): allocate block.block.size bytes; sets data, pool,
    /// pool_offset, gpu_address
    virtual void pool_alloc(TaskBlock& block) = 0;
    /// the flushes (f_803616d0's tail and the header's: nvnMemoryPoolFlushMappedRange when the pool's flags bit 2)
    virtual void flush(const TaskBlock& block) = 0;
};

/// The record's state the function reads and writes
struct TaskRecord {
    uint32_t mode = 0;                 // +0x10 (read)
    uint32_t lists = 0;                // +0x18
    uint32_t toggle = 0;               // +0x1c
    std::vector<TaskBlock> headers;    // +0x30 (count +0x28)
    TaskBlockSet set;                  // +0x40 (count +0x38); set.index is the record's +0x1c at the end
};

/// The member table cull_task_block_create gives a block (offsets and types) and its size
void task_block_layout(uint32_t n, int32_t s_words, int32_t b_bytes, bool stride_col3, std::vector<BlockMember>& members,
                       uint32_t& size);

void cull_task_block_create(TaskRecord& rec, uint32_t n, int32_t s_words, int32_t b_bytes, TaskBlockCreateHooks& h);

}  // namespace hr::port::foliage
