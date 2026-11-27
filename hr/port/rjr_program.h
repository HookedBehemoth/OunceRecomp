// Verified against 0x8008fc00 .. 0x8008fc60, 0x80090478 .. 0x80090480, 0x80093cbc .. 0x80093cc8, 0x8008fd50 .. 0x8008fd94, 0x80444424 .. 0x8044448c, 0x80521bb8 .. 0x80521cb0, 0x80521df0 .. 0x80521e18 by line on 2026-11-27: 1 deviation fixed
//   rjr_binding_entries: the query hook 0x80521df0 is f_83607df0([SI+0x80], [SI+0x70], entry) and its bit 0 sets
//     w[SI+0x54] |= 0x18 (0x80521e0c); the port dropped both. SIGNATURE CHANGE: hook_rjr_binding_query now takes
//     (query, [SI+0x70], entry) and returns the result; RjrItem gains q70.
//   rjr_program_entry: e == -1 takes the entry [g_84cb5d10] = 0x84ea2758 (0x80090478), not an immediate exit; that
//     entry is zeroed by its static initializer 0x80e4d170 and has no other writer (its only other reference, f_83613d40
//     +0x2dc, reads it), so its [entry] == 0 exit 0x80093cbc gives the same nullptr (I).
//   Checked: the program choice reads ctx+0x62, ctx+0x39, SI+0x2c.., SI+0x3b.., SI+0x5f, SI+0x60 and the entry only; the
//   entry (r1021) is not reassigned in draw_material_bind and the only program bind ([[g_84cad9c8]], 0x8008fd80) takes
//   [entry+8]. The record is not an argument (x0 ctx, x1 SI, w2 0); the 0x40 clone reads the record at +8, +0xe, +0x10
//   only (0x80087470, 0x8008747c, 0x800874ac, 0x80087538, 0x80087db8); the pass word ctx+0 is read at 0x800900c0 /
//   0x800904c4 for render state, after the entry is fixed. The claim below holds.
// The program a render_job_record draw binds: draw_material_bind's slot and entry choice, and the load-time tables it
// reads (the shape's slot -> entry table and the item's entries).
//
// Ranges:
//   draw_material_bind 0x8008fc00..0x8008fc60 (the slot p, the entry e, the two no-draw exits 0x80090478 / 0x80093cbc),
//     0x8008fd50 (the program object [entry+8] taken for the bind);
//   shape_material_list_driver 0x80444424..0x8044448c (the slot table SR+0x5d0..0x5e6: a new entry index for each
//     owning slot with a program, the owner's index for an alias);
//   draw_binding_entries_init 0x80521c58..0x80521cb0 (the item's entries from the owning slots).
//
// Callers: render_job_record 0x8008758c (draw_material_bind(ctx, SI, 0)); draw_occlusion_gated and others (U).
// shape_material_list_driver: the shape's load (file + load). draw_binding_entries_init: the item's setup (U: callers).
//
// Fields read:
//   ctx+0x62 = b[K+0x30] (the pass key's slot override), ctx+0x39 = b[K+4] (the pass byte) (game logic: the pass key);
//   SI+0x2c.. the pass byte -> slot map (the identity 0..14, draw_binding_entries_init 0x80521ccc), sb[SI+0x3b + p]
//     the slot -> entry (copied from SR+0x5d0.., 0x80521b00), [SI+0x60] the entries, b[SI+0x5f] their stride (port);
//   SR+0x18 + 0x40u the slot's program, +0x20 + 0x40u its program object, +0x28 + 0x40u its render state (b58 bit 1:
//     SI+0x59 |= 4), b[SR+0x3d + 0x40u] the slot that owns u's program (file + load).
//
// The choice (C): p = b[ctx+0x62], or b[SI+0x2c + b[ctx+0x39]] when that is 0xff; e = sb[SI+0x3b + (int8)p] (the add is
// sxtb); e == -1: the entry [g_84cb5d10] (zeroed: no draw); entry = [SI+0x60] + b[SI+0x5f]·e (smaddl); [entry] == 0: no draw; the program = [entry+8].
// No other input: the record (its sort key +0, its LOD), the instance's scale and the pass word are not read for it.
//
// U: the table's value for a slot without a program (the code leaves it; its initial value is set before 0x80444424).
// After each entry written with [SI+0x80] != 0: f_83607df0([SI+0x80], [SI+0x70], entry) bit 0 -> w[SI+0x54] |= 0x18
// (hook_rjr_binding_query; the path flags' gate bits 3 and 4, rjr_draw_path).
#pragma once

#include <cstdint>

#include "port/rjr_types.h"

namespace hr::port {

/// A slot u of SR (0x40 bytes at SR + 0x40u; the fields used here)
struct RjrShapeSlot {
    uint64_t q18 = 0;               // the program (0: the slot is empty)
    uint64_t q20 = 0;               // the program object
    const uint8_t* q28 = nullptr;   // the render state (its +0x58 read)
    uint8_t b3d = 0;                // the owning slot
};

constexpr int kRjrSlots = 23;       // 0x5c0 / 0x40 (0x80444454), 0x17 (0x80521c50)

/// HOOK f_83607df0 ([SI+0x80], [SI+0x70], entry) (draw_binding_entries_init 0x80521dfc, [SI+0x80] != 0, after an entry
/// is written): bit 0 set: w[SI+0x54] |= 0x18
uint32_t hook_rjr_binding_query(const void* query, const void* q70, RjrProgEntry* entry);

/// draw_material_bind 0x8008fc00..0x8008fc60: the entry the draw binds, nullptr for no draw
const RjrProgEntry* rjr_program_entry(const RjrCtx& ctx, const RjrItem& si);

/// shape_material_list_driver 0x80444424..0x8044448c: table = SR+0x5d0 (23 bytes)
void rjr_slot_table(const RjrShapeSlot slots[kRjrSlots], uint8_t table[kRjrSlots]);

/// draw_binding_entries_init 0x80521c58..0x80521cb0: the entries of SI from SR's owning slots (SI+0x59 |= 4)
void rjr_binding_entries(RjrItem& si, uint8_t* entries, uint8_t& b59, const RjrShapeSlot slots[kRjrSlots]);

}  // namespace hr::port
