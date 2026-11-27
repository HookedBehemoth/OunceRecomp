// Verified against 0x80828170 .. 0x8082881c, 0x80828e10 .. 0x80829558 (minus the spread blocks) by line on 2026-11-27:
// Verified against 0x8082881c .. 0x80828e0c, 0x80829250 .. 0x808294ac by line on 2026-11-27: 0 deviations fixed
//   (ring_copies_refresh; its re-read h88 / +0x84 / +0x10 / +0x78: nothing stores them after 0x80828364 but the
//   ring step (and #0xfffc keeps the count) and the dirty word; the identity writers store only through ctx+0x10.
//   The refresh calls vtable +0x28 directly (2 per block address, 2 per flush, before the pool test) where the
//   main function's devirtualizes it, and takes both slots by sxtw + madd: behind ring_block / ring_block_flush the
//   same for a side-effect-free vfunc and slots < 2^31)
//   0 deviations fixed, 3 listed (on the literal form, hr/port/shape_block.cpp; this file is its readability pass,
//   object code identical: work/handover/tools/port_neutral.py)
//   comments: the identity / zero constants read from the image ([g_84c9dee0] = 0x83f04fc4: the 3x4 identity rows,
//   [g_84c9ddc0] = 0x83f04f90: 0, 0, 0)
//   listed: (1) 0x8082881c..0x80828e0c and 0x80829250..0x808294ac (the dirty spread over the ring copies) is
//     ring_copies_refresh below, a function of its own here (the code inlines it; the main function's object code is
//     the verified one with the call's target renamed: port_neutral.py); (2) the ring block address and the pool flush are the integration's
//     (block::ring_block, block::ring_block_flush); (3) member 7's block address uses sxtw + madd (0x808285d0) where
//     members 0 / 5 use umaddl: the same for every slot < 2^31 (h[+0x84] * 3 + 3 always is); fmul operand order
//     differs from the code in a few products (the sphere rows 1, 2: c.y * R; NaN payload only)
//
// Translation unit: 0x80828170..0x80829558, one function (1274 instructions; no ported neighbour within 216
// functions). Likely original unit (I): the engine's model instance placement (the instance's world transform and
// its ring of c4 block copies).
//
// An instance's world matrix, set in full: R = rows · scale (and, with a world sphere to keep or compute, the sphere
// R c + t with the largest scale times the radius), optionally with the translation split off into member 5, then
// R = R · A (the unit's model matrix). The result goes into the instance's next ring copy of c4: member 0 the rows,
// member 5 the split translation (or 0), member 7 R's translation, each marking its member dirty for the other copies;
// an identity instance stores the constants through the ring writers instead.
//
// Callers: cull_cpu_shapes 0x8009bb80 (0x8009c78c..0x8009cb4c, the instance loop) and 4 others. Fields read
// (block/types.h ShapeInstance, game logic: the placement; MemberTable, engine).
#pragma once

#include <cstdint>

#include "port/block/types.h"

namespace hr::port::model {

using block::MemberTable;
using block::RingContext;
using block::ShapeInstance;

/// The integration: f_80a3dfc0(ctx, member, src, copy), member `member` (0x30 bytes, the 3x4 at src) into copy `copy`
void ring_member_write_mat34(RingContext& ctx, uint32_t member, const float* src, uint32_t copy);
/// The integration: f_835b2450(ctx, member, src, copy), member `member` (3 floats at src) into copy `copy`
void ring_member_write_vec3(RingContext& ctx, uint32_t member, const float* src, uint32_t copy);
/// The ring copies' refresh, inline in model_world_matrix_set_full at 0x8082881c..0x80828e0c and
/// 0x80829250..0x808294ac (called there with a copy count >= 2 and a stale member in the current copy). A set bit
/// of the dirty word marks a member stale in a copy (member_dirty_bit). Walking back from the current copy over the
/// others, newest first (cur - 1, cur - 2, .. mod count), every member stale in the current copy and fresh in that
/// other copy is copied from it into the current copy's block (members 0..9 by the table's offsets, 10..17 the 16-byte
/// rows of entry 14) and marked fresh; the block is then flushed (once per other copy that had something to give), and
/// the walk ends when no stale member is left or every other copy was visited. The same code is inlined in cull_cpu_shapes (instance_slot_copy,
/// 0x8009cd1c..0x8009d2d8). Meaning of the rows unknown (rule C).
void ring_copies_refresh(ShapeInstance& inst, const MemberTable& tab);

/// model_world_matrix_set_full 0x80828170 (s0 radius, I, center [unit+0x60], A [unit+0x48]+0x40 (3x4 rows), w3:
/// bit 0 splits the translation off)
void model_world_matrix_set_full(float s0, ShapeInstance& inst, const float* center, const float* a, uint32_t w3,
                                 const MemberTable& tab);

}  // namespace hr::port::model
