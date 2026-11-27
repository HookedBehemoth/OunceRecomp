// Verified against 0x80087590 .. 0x80087624, 0x80087708 .. 0x8008773c, 0x80087dc4 .. 0x80087e10, 0x80088458 .. 0x8008845c, 0x80088534 .. 0x80088564, 0x800885e8 .. 0x8008860c by line on 2026-11-27: 0 deviations fixed
//   No deviation. Checked: w21 = w22 | w23 (0x80085cd8) is stored once ([sp+0xa4], 0x80085d48) and every later w21 is a
//   reload of it (0x80087460..0x800894f4: the scratch uses at 0x8008774c, 0x800881d0, 0x800883b4, 0x8008859c, 0x80088a3c
//   are restored before the next record); w22 in {0, 0x80, 0x82, 0xc1, 0xc3}, w23 in {0, 8}: w21 never has bit 4, so
//   gate c and the (w9 & 0x41) == 0 exit are unreachable. w[SI+0x54] bits 3, 4 can be set (draw_binding_entries_init
//   0x80521e0c), so only w21 makes them so.
// render_job_record's path choice after a successful draw_material_bind: the occlusion gates, then the whole mesh, the
// precompiled per-view list, the occluder submesh path or the run loop.
//
// Ranges: render_job_record 0x80087590..0x80087624, 0x80087708..0x8008773c, 0x80087dc4..0x80087e10, 0x80088458,
// 0x80088534..0x80088564 (the gates), 0x800885e8 (count 0), 0x800885f0..0x8008860c (gate c). The sum
// ctx+0x50 += w22 is the caller's (0x80087628..0x8008763c).
//
// Callers: rjr_record_loop (0x8008758c: draw_material_bind's bit 0 set).
//
// Fields read:
//   w[SI+0x54] the path flags, re-read after each gate (owner port: the shape item, writers draw_binding_entries_init
//     0x80521c34 and U); [SI+0x80] the gate object; [SI+0x68] SR; [SI+0x78] the per-view lists; [SI+8] M, h[SI+0x18];
//   the draw flags w21 = [sp+0xa4] (rjr_job_mask) and its bit 3 [sp+0x78] (0x800875a0);
//   b[ctx+0x38] the view slot, b[ctx+0x63] the view index, ctx+0xe8 the occluder, [ctx+0x18] P (+0x18 the views).
//
// The choice (C), with w8 = w[SI+0x54], w9 = w8 & w21:
//   (w8 & w21 & 8): gate a; its bit 0 clear: no draw, no count (the caller's tail only);
//   w8 bit 5: gate b (no result read);
//   (w9 & 0x51) == 0: the whole mesh; else w9 bit 4: gate c then the list's w268 (unreachable: w21 has no bit 4, I);
//   else (w9 & 0x41) == 0: 0 (unreachable for the same reason); else w9 bit 1, Lr = [SI+0x78] + 0x18·b[ctx+0x38]
//   non-null ([SI+0x78] tested) and L == sb[Lr+0x10]: the list; else w9 bit 7 and the occluder non-null: the occluder
//   path; else the run loop.
#pragma once

#include <cstdint>

#include "port/rjr_types.h"

namespace hr::port {

/// HOOK occl_gating_a 0x83607fc0 ([SI+0x80], a1, b[ctx+0x38], 0): bit 0 set: draw
uint32_t hook_rjr_occl_gating_a(const void* query, const RjrJob* job, uint8_t view_slot, uint32_t zero);
/// HOOK occl_gating_b 0x83607730 (SI, ctx): the query begin (result not read)
void hook_rjr_occl_gating_b(const RjrItem* si, const RjrCtx* ctx);
/// HOOK occl_gating_c 0x83607e80 ([SI+0x80], a1, b[ctx+0x38]): result not read
void hook_rjr_occl_gating_c(const void* query, const RjrJob* job, uint8_t view_slot);

/// The path choice. Returns false when gate a refuses (no count added); else true with *tris = w22.
bool rjr_draw_path(const RjrCtx& ctx, const RjrItem& si, uint32_t L, uint32_t w21, int32_t* tris);

}  // namespace hr::port
