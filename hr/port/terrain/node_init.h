// STATUS: verified against f_80a36ff0 0x80a36ff0..0x80a371c8 and f_83a6a4e0 0x83a6a4e0..0x83a6a51c by line on
// 2026-11-27: 0 deviations fixed (hook f_80062b70: {pointer, size} reloaded after it, as the engine does);
// tests/terrain_node_init seeds 1..3: 0 differ, coverage 133 / 133 (B19 by a stub rewriting the pointer; the real
// f_80062b70 never does), mutations 6 / 6.
//
// The tscb area tree's node setup. tera_scene_load_tscb calls f_80a36910 (437 instructions, not ported: the get-or-
// create of the node at a point, growing the root by doubling and descending through the child offsets g_84cd9030;
// allocation through f_8005ebe0, the heap's vfunc +0x30 or aligned_alloc; each new node 0x58 bytes, +0 =
// 0x3fffffffffff00c0, +0x4c = -1) for every area record with data, which links each node it creates with:
//
// tera_node_init = f_80a36ff0 (118 instructions; x0 the node, x1 the arguments TeraNodeInitArgs): with a parent,
// returns 0 when the parent's child slot is taken, else links the node (parent, child index in bits 4..6, the slot);
// then the serial (+4 low 30 bits), kHasData (bit 7, always set here) and the level (low nibble) from the arguments;
// the depth (ancestors counted) and the path (bits 4..5 of each byte up the chain, the node's own lowest, shifted by 2
// per step mod 32) are formatted "%X%X%08X" (lz, depth, path) by f_80062b70 into a 0x20-byte buffer (a hook), whose
// last byte is cleared; the name is the first min(strlen, 10) bytes (strlen past 0x400000: 0), terminated, its length
// at +0x4b, +0x4a = 0, and +0x4c = ~crc32 (A64 CRC32X / W / H / B, polynomial 0x04c11db7 reflected, from -1) of those
// bytes: one 8-byte step when strlen >= 8, then 4 / 2 / 1 by the bits of the length. Returns 1.
//
// tera_node_attach = f_83a6a4e0 (15 instructions; x0 the parent, w1 the child index, x2 the child): the old root
// under the new one when f_80a36910 doubles the root; 0 when the child is null or the slot is taken, else links it
// (the child's parent, its bits 4..6 = index & 7, the slot, index sign-extended) and returns 1.
//
// The area's own data: tera_scene_load_tscb then overwrites the node's name with the record's (+0x60) and its crc,
// sets bit 7 (kHasData) from the record's +0x40 byte and calls tera_node_resources_set (resource_slots.h).
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/terrain/ground_select.h"

namespace hr::port::terrain {

/// f_80a36ff0's x1 (f_80a36910's stack block)
struct TeraNodeInitArgs {
    TeraNode* parent;                   // +0x00 (null: no link)
    int32_t child_index;                // +0x08 (ldrsw)
    uint32_t size_lz;                   // +0x0c (the name's first number; at the root: rbit / clz of scene +0x20's bits)
    uint32_t serial;                    // +0x10 (the scene's counter +0x2db4)
    uint8_t level;                      // +0x14 (low nibble used)
};
static_assert(offsetof(TeraNodeInitArgs, child_index) == 0x08);
static_assert(offsetof(TeraNodeInitArgs, serial) == 0x10);
static_assert(offsetof(TeraNodeInitArgs, level) == 0x14);

/// The buffer f_80062b70 formats into ({pointer, size}: sp, size 0x20)
struct TeraNameBuffer {
    char* data;                         // +0x00
    int32_t size;                       // +0x08 (ldrsw after the call)
};
static_assert(offsetof(TeraNameBuffer, size) == 0x08);

/// f_80a36ff0: 1 when initialised, 0 when the parent's slot is taken
uint32_t tera_node_init(TeraNode* node, const TeraNodeInitArgs* args);
/// f_83a6a4e0
uint32_t tera_node_attach(TeraNode* parent, int32_t index, TeraNode* child);
/// crc32x / crc32w / crc32h / crc32b: the A64 CRC-32 step over the low `bits` bits of value (reflected 0xedb88320)
uint32_t tera_crc32_step(uint32_t crc, uint64_t value, uint32_t bits);

// ---- engine functions the integration defines ----

/// f_80062b70 (the buffered format; here (buffer, "%X%X%08X", lz, depth, path)): the buffer's bytes as the engine's
/// util_vsn_printf writes them, at most size bytes
void tera_name_format(TeraNameBuffer* buffer, const char* format, uint32_t lz, uint32_t depth, uint32_t path);

}  // namespace hr::port::terrain
