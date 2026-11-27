// Verified against actor_records_read_a 0x82c1d750 (0x82c1d794..0x82c1d7c0, 0x82c1dc7c..0x82c1dedc; the rest read for
// writes into the block and for [L+0x18] / [L+0x20] / [L+0x28] between the spans: none) by line on 2026-11-27:
// 0 deviations fixed (one comment corrected: which records step 2 reads). Unicorn test tests/gather_list_reset: 5000
// cases on seeds 1..3, 0 differ
//
// The CPU writer of the moss and forest mesh stages' gsys_user3 (STOPGAP(moss-user3)). Those drawers (0x82c024f0,
// foliage_forest_draw) bind name 4 = b+0x1b0, b = [mgr+0x338] the foliage culling object b: the block ring of the
// gather list at b+0x1a8 (cull_list_bind_named takes the list + 8: cur +0x18, ring count +0x20, ring +0x28, 0x90 per
// block). vegetation_mesh_placement binds the same list as FoliageSsboGather (0x80883e10); the GPU fills it.
// cull_object_b_frame 0x80586fd0 (from cull_frame_begin) calls actor_records_read_a on b+0x80, b+0x1a8 and b+0x2d0
// (0x80587530..0x80587544). For the list L, it:
//   1. flips: when [L+0x14] >= 2 (unsigned), [L+0x18] = 1 - [L+0x18];
//   2. selects the block ring[c], c = [L+0x18] < [L+0x20] ? [L+0x18] : 0 (unsigned; smaddl takes c signed, which
//      only matters for [L+0x20] > 0x80000000), reads its counts (members 0, 2, 3, 6..11 and, when byte [L] == 1, 1
//      and 4, then min(m1's count, 0x400) member 13 records of 0x40 bytes) into L's actor record state (not ported:
//      game logic outside the block; the reads write nothing in the block);
//   3. selects the same block again and stores 0 to the first word of members 0, 2, 3, 6, 7, 8, 9, 10, 11, then
//      (byte [L] == 1) 1 and 4, at [block+0x18] + member offset ([[block+0x10]] + 12 * m + 4); no copy offset is
//      added. Members 5, 12 and above (the records) are not written;
//   4. flushes the block's mapped range when its pool [block+0x30] has flag bit 2 (not reproduced), then reads m0's
//      count (loaded in step 2) member 12 records of 0x30 bytes (0x82c1e020..; not ported).
// The block alignment vfunc +0x28 calls (results unused) are not reproduced. The rest of the block (the records and
// the other members) is the GPU's: the gather dispatches write it after this reset.
#pragma once

#include <cstdint>
#include <vector>

#include "port/foliage/task_block_fill.h"

namespace hr::port::foliage {

struct GatherBlock {
    uint8_t* data = nullptr;              // [block+0x18]
    std::vector<BlockMember> members;     // [[block+0x10]] (at least 12 entries)
};

struct GatherList {
    uint8_t flag = 0;                     // byte [L]: 1 also resets members 1 and 4
    uint32_t ring_count = 0;              // [L+0x14]: the flip needs >= 2
    uint32_t cur = 0;                     // [L+0x18]
    std::vector<GatherBlock> ring;        // [L+0x28], [L+0x20] entries (ring[0] must exist: read when [L+0x20] is 0)
};

/// Step 1: the flip; returns the selected block's index (step 2's c)
uint32_t gather_list_flip(GatherList& list);
/// Step 3: the count reset of the selected block
void gather_list_counts_reset(GatherList& list);

}  // namespace hr::port::foliage
