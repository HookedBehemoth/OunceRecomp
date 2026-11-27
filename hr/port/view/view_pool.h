// Verified against 0x80354af4 .. 0x80354b20, 0x80354f08 .. 0x80354f40, 0x80355380 .. 0x80355640 by line on 2026-11-27:
//   0 deviations fixed (on the literal form, hr/port/view_block.cpp and view_member_copy.cpp; this file is its
//   readability pass, object code identical: work/handover/tools/port_neutral.py)
//   (the callers' list corrected to the bl addresses, all 8 named; the labels.txt note agrees on the direction)
//
// Translation unit: 0x80354ac0..0x80355640 (ubo_view_pool_write and, adjacent, ubo_block_member_copy). Likely
// original unit (I): the engine's per-view uniform pool (agl::UniformBlock copy helpers of the model-scene views).
//
// The c3 member copies between views. ubo_block_member_copy copies the members first..last of one block's copy into
// another block's copy at its member dst_first (a0 is the SOURCE, a1 the DESTINATION: memcpy(x0 = a1's address, x1 =
// a0's), C at 0x803554dc..0x803554f8). ubo_view_pool_write uses it, for a view index != 0, to give the view view 0's
// m3 (the clock phases), m5..m13, m15, m19 and m25; only the m3 copy is ported here (0x80354f0c..0x80354f40, the bl
// at 0x80354f40: the rest of the function is m0, m1, m4 and the other copies). Both ways out of the a6 bit 0 test at
// 0x80354f08 reach it (the m0 -> m4 copy 0x80355270..0x8035529c branches back to 0x80354f0c); the function's entry
// gate (a5 bit 0 or SceneViewFlag::kWritten, 0x80354b24..0x80354b2c) is the caller's.
//
// Callers of ubo_block_member_copy (all 8 bl): ubo_view_camera_write 0x806dd6b4 (src = dst = this view, m0 -> m4, on a
// cut: a1 bit 0); ubo_view_pool_write 0x80354b74 (m0 -> m4 from the previous copy), 0x8035529c (m0 -> m4 on a cut),
// and for a view index != 0 0x80354f40 (m3), 0x80354f6c (m5..m13), 0x80354f98 (m15), 0x80354fc4 (m19), 0x80354ff0
// (m25), each from view 0 into this view. Fields read: the two blocks (view/types.h): the alignment slot, the member
// table (src: entries src_first and src_last; dst: entry dst_first), +0x20, the CPU base, +0x40, +0x48, +0x4a.
#pragma once

#include <cstdint>

#include "port/view/types.h"

namespace hr::port::view {

/// A copy index meaning "the block's current copy"; a sub-slot meaning "the source's"
constexpr uint32_t kCurrentCopy = 0xffffffffu;
constexpr int32_t kSourceSubSlot = -1;

/// ubo_block_member_copy's arguments: a2 src_first, a3 src_last, a4 dst_first, a5 dst_last (unused), a6 src copy
/// (kCurrentCopy: src's current), a7 src sub-slot, stack a8 dst copy (kCurrentCopy: a6, and when that is
/// kCurrentCopy too, dst's current), stack a9 dst sub-slot (kSourceSubSlot: a7)
struct MemberCopyArgs {
    int32_t src_first = 0;               // w2
    int32_t src_last = 0;                // w3
    int32_t dst_first = 0;               // w4
    int32_t dst_last = 0;                // w5 (not read)
    uint32_t src_copy = kCurrentCopy;    // w6
    int32_t src_sub = 0;                 // w7
    uint32_t dst_copy = kCurrentCopy;    // [sp+0] (w15)
    int32_t dst_sub = kSourceSubSlot;    // [sp+8] (w12)
};

/// ubo_view_pool_write 0x80354f0c..0x80354f40: ubo_block_member_copy(view 0, view index, 3, 3, 3, 3, -1, 0, -1, -1)
/// when index != 0 (index is a1 after the 0x80354af4 clamp: a1 >= count gives view 0 for the view, a1 stays a1)
void view_pool_m3_copy(const ViewArray& v, uint32_t a1);

/// ubo_block_member_copy 0x80355380 (src, dst, ...)
void ubo_block_member_copy(const ViewBlock& src, const ViewBlock& dst, const MemberCopyArgs& a);

}  // namespace hr::port::view
