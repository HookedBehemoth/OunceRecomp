// Verified against 0x80087460 .. 0x800876e4, 0x800876e8 .. 0x80087704, 0x80087cb4 .. 0x80087dc0 (exit only), 0x800882b0 .. 0x80088308, 0x800884a4 .. 0x800884ac, 0x80088568 .. 0x8008858c by line on 2026-11-27: 0 deviations fixed
//   No deviation. The group block returns to 0x80087490 with the record's +8 / +0xe reloaded (0x80087db8), the class
//   block to 0x800874ac; the class block does not touch the record (x19).
// render_job_record's record loop for the job mask 0x40 (its inline clone; the other masks run the same body from the
// table g_84c29878, not ported): per record, the state group and class, the model's block bind, the item's drawer,
// the geometry mode, draw_material_bind, the draw path, the block's dirty mark and bind.
//
// Ranges: render_job_record 0x80087460..0x800876e4 (the loop), 0x800876e8..0x80087704 (the item's own drawer),
// 0x800882b0..0x800882fc (the geometry mode), 0x80088300..0x80088308 (the block count vfunc), 0x800884a4..0x800884ac /
// 0x80088568..0x8008858c (the class adjust), 0x800884b0..0x800884d4 / 0x800884d8.. (the inline command copies, folded
// into the hooks). Hooked: the state-group block 0x80087cb4..0x80087dc0, the class block 0x80087810..0x80087cb0,
// draw_material_bind 0x8008fc00 (its program choice is hr/port/rjr_program.h). The loop's exit 0x80086694 (the job's
// end) is the caller's.
//
// Callers: rjr_job_mask (the dispatch, mask 0x40: 0x80086634 -> 0x8008746c).
//
// Fields read:
//   the record (port: cull_cpu_shapes): +8 the mask, +0xe (bits 0..3 the class, 4 the group, 6..9 L, 10), +0x10 SI;
//   w[K+0] the item mask (w24); w[ctx+0x68] the class mask; b[ctx+0x5a] / sb[ctx+0x5b] the last class / group;
//   w[ctx+0x5c] bits 13 (the class's 0x40), 14 (the geometry mode 1); b[ctx+0x3b] the last geometry mode;
//   SI: [SI] (+0x58 the drawer), [SI+8] M, h[SI+0x18], h[SI+0x1e] bits 4..7 the LOD limit, [SI+0x68] SR (b69e);
//   M: [M] (+0x1e8 the block count function, default [g_84ca30f8]: h[M+0xf4]), [M+0x40] + 0x100·v + 0x68 X, [M+0x48];
//   X (game logic: the model's per-view uniform blocks): h0c, b0f, w18, +0x20 the dirty bytes, +0x50 the buffer.
//
// The block bind (C, 0x80087640..0x800876dc), w19 = count·v + h[SI+0x18] with count = h[M+0xf4] (or the function's):
// i = X.h0c·X.b0f + w19, taken as 0 unless i < X.w18 (unsigned); X.q20[(int32)i] |= 1; the address is X's buffer +
// 32·(X.h0c·X.b0f + w19) (the unclamped index, a 32-bit product zero-extended).
#pragma once

#include <cstdint>

#include "port/rjr_types.h"

namespace hr::port {

/// HOOK 0x80087cb4..0x80087dc0: the state group's state (group = h0e bit 4); stores ctx+0x5b = group and writes
/// ctx+0x58, +0x5a, +0x60, +0x5c (U: which bits), ctx+0x135 (sp+0x25d)
void hook_rjr_state_group(RjrCtx& ctx, const RjrRecord& rec, uint32_t group);
/// HOOK 0x80087810..0x80087cb0: the class's state (cls = w20, low byte compared); stores ctx+0x5a
void hook_rjr_state_class(RjrCtx& ctx, const RjrRecord& rec, uint32_t cls);
/// HOOK [[M]+0x1e8](M) (0x80088300) when not [g_84ca30f8]: the block count per view
uint32_t hook_rjr_block_count(const RjrModel* m);
/// HOOK [[g_84cadad0]](cmd, 1) (0x80087524) or the inline word 0x80010e2a - 0x8de (0x800884b0) when w[[g_84ca2dd8]]
/// != 0 and room; cmd+0x10 = 1 stored first
void hook_rjr_block_begin(uint64_t cmd);
/// HOOK [[SI]+0x58](SI, ctx, L, w21) (0x800876f8) when not [g_84cb5dc0]: the item draws itself
void hook_rjr_item_draw(const RjrItem* si, RjrCtx* ctx, uint32_t L, uint32_t w21);
/// HOOK [[g_84cae798]](cmd, mode) (0x800882cc): the geometry mode
void hook_rjr_geometry_mode(uint64_t cmd, uint8_t mode);
/// HOOK draw_material_bind 0x8008fc00 (ctx, SI, 0): bit 0 set: draw (its entry choice: rjr_program_entry)
uint32_t hook_rjr_draw_material_bind(RjrCtx* ctx, const RjrItem* si, uint32_t zero);
/// HOOK [[g_84ca9c40]](&X+0x50) (0x800876a0): the block buffer's GPU address
uint64_t hook_rjr_block_address(const uint64_t* buffer);
/// HOOK [[g_84cadad8]](cmd, 1, addr) (0x800876d8), or the inline 8 words 0x800884d8.. when w[[g_84ca2dd8]] != 0,
/// w[cmd+0x18] == 0 and room; cmd+0x10 = 1 stored first
void hook_rjr_block_bind(uint64_t cmd, uint64_t address);

/// The globals the loop compares function pointers with
struct RjrGlobals {
    uint64_t g_84ca30f8 = 0;   // the default block count function
    uint64_t g_84cb5dc0 = 0;   // the default item drawer
};

/// The 0x40 clone's loop over the records [first, end) of the job (x25[x28], x28 < x22). w24 = w[K+0], w21 = the draw
/// flags (rjr_job_mask)
void rjr_record_loop(RjrCtx& ctx, const RjrRecord* const* recs, int64_t first, int64_t end, uint32_t kmask, uint32_t w21,
                     const RjrGlobals& g);

}  // namespace hr::port
