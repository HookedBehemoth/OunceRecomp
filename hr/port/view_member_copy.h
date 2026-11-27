// Verified against 0x80355380 .. 0x80355640 by line on 2026-11-27: 0 deviations fixed
//   (header only: the callers' list corrected to the bl addresses, all 8 named; the labels.txt note now agrees on
//   the direction)
// ubo_block_member_copy 0x80355380..0x80355640 (177 instructions, whole): copy the members first..last of one
// uniform block's copy into another block's copy, at the destination's member dst_first.
//
// Direction (C, 0x803554dc..0x803554f8): a0 is the SOURCE, a1 the DESTINATION: memcpy(x0 = a1's address, x1 = a0's).
//
// Callers (all 8 bl): ubo_view_camera_write 0x806dd6b4 (src = dst = this view, m0 -> m4, on a cut: a1 bit 0);
// ubo_view_pool_write 0x80354b74 (m0 -> m4 from the previous copy), 0x8035529c (m0 -> m4 on a cut), and for a view
// index != 0 0x80354f40 (m3), 0x80354f6c (m5..m13), 0x80354f98 (m15), 0x80354fc4 (m19), 0x80354ff0 (m25), each from
// view 0 into this view.
//
// Fields read (all on the two blocks, hr/port/view_block_types.h): B+0 the alignment slot, B+0x10 the member table
// (src: entries a2 and a3; dst: entry a4), B+0x20, B+0x38 the CPU base, B+0x40, B+0x48, B+0x4a. a5 (dst_last) is
// not read.
#pragma once

#include <cstdint>

#include "port/view_block_types.h"

namespace hr::port {

/// The arguments: a2 src_first, a3 src_last, a4 dst_first, a5 dst_last (unused), a6 src copy (-1: src's current),
/// a7 src sub-slot, stack a8 dst copy (-1: a6, and when that is -1 too, dst's current), stack a9 dst sub-slot
/// (-1: a7)
struct ViewMemberCopyArgs {
    int32_t src_first = 0;   // w2
    int32_t src_last = 0;    // w3
    int32_t dst_first = 0;   // w4
    int32_t dst_last = 0;    // w5 (not read)
    uint32_t src_copy = 0xffffffffu;   // w6
    int32_t src_sub = 0;               // w7
    uint32_t dst_copy = 0xffffffffu;   // [sp+0] (w15)
    int32_t dst_sub = -1;              // [sp+8] (w12)
};

/// HOOK libc_memcpy (the tail call at 0x803554f8): the bytes at the source address to the destination address
void hook_view_memcpy(uint64_t dst, uint64_t src, int64_t size);

/// ubo_block_member_copy(src, dst, ...)
void view_member_copy(const ViewBlock& src, const ViewBlock& dst, const ViewMemberCopyArgs& a);

}  // namespace hr::port
