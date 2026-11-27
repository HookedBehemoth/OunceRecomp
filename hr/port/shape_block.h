// Verified against 0x814e86b0 .. 0x814e8794, 0x8009ba60 .. 0x8009bb44, 0x8009b8a0 .. 0x8009ba58, 0x800a87a0 .. 0x800a898c, 0x80828170 .. 0x8082881c, 0x80828e10 .. 0x80829558 (minus the spread blocks), 0x800a95d8, 0x800a97c4 .. 0x800a9904, 0x800ab350 .. 0x800ab368, 0x800abeac .. 0x800abec8 by line on 2026-11-27: 0 deviations fixed, 4 listed
//   fixes: none in code; comments: f_800a87a0 ends at 0x800a898c (the per-view slot and the non-default count
//     blocks 0x800a893c..0x800a8988 lie past 0x800a893c), model_world_matrix_set_full's identity / zero constants read
//     from the image ([g_84c9dee0] = 0x83f04fc4: the 3x4 identity rows, [g_84c9ddc0] = 0x83f04f90: 0, 0, 0)
//   listed: (1) model_world_matrix_set_full 0x8082881c..0x80828e0c and 0x80829250.. (the dirty spread over the ring
//     copies) is hook_shp_instance_dirty_spread, not ported; (2) the ring block address (the vtable +0x28 alignment
//     vfunc, g_84cb4fa8 / other vtables) and the pool flush (g_84cad820 flags bit 2, g_84cadbd0 over the 0x40-aligned
//     range from b[buf+0x4a] >> 4, h[buf+0x48]) are hooks; (3) member 7's block address uses sxtw + madd (0x808285d0)
//     where members 0 / 5 / the seed use umaddl: the same for every slot < 2^31 (h[+0x84] * 3 + 3 always is);
//     (4) fmul operand order differs from the code in a few products (the sphere rows 1, 2: c.y * R; NaN payload only)
// The c4 (gsys_shape) per-model / per-shape block writers: the world rows (+0x00..+0x2c), +0x30, the world offset
// (+0x40..+0x48), the seed (+0x34) and, for instances, member 7 (+0x50).
//
// Functions (C: read from the asm):
//   shape_world_block_write   f_814e86b0 0x814e86b0..0x814e8794 (57 insns): one unit shape's block: +0x00..+0x2c the
//                             transpose of a 4x4 column-major matrix's rows 0..2, +0x30 = b[res+0x5a], +0x40.. =
//                             memcpy of the item's staging (+0x50, size [+0x58] sbfx 34 & ~3)
//   shape_world_write_units   f_8009ba60 0x8009ba60..0x8009bb44 (57): every shape with b[+0xd] == 0, matrix = the bone
//                             world [skel+0x20] + 0x40 h[res+0x54]
//   shape_world_write_billboard f_8009b8a0 0x8009b8a0..0x8009ba58 (110): per view, every shape with b[+0xd] != 0,
//                             matrix = the bone world, or the billboard matrix (hr/port/shape_billboard_matrix.cpp)
//   shape_unit_seed_write     f_800a87a0 0x800a87a0..0x800a898c (123): the unit's +0x34 (member 2) in every copy
//   model_world_matrix_set_full 0x80828170..0x80829550 (1274): the instance's world (member 0), offset (member 5),
//                             member 7 and its world sphere; the dirty spread over the ring copies (0x8082881c..
//                             0x80828e0c) is a hook (not yet ported)
//   shape_instance_seed_store the +0x34 store of shape_block_lod_seed_write 0x800a9540 (0x800a95d8 ldr s15, [S+8];
//                             0x800a97c4..0x800a9864): one instance's seed, (float)w[[I+0x18]+8] * 2^-32
//
// Callers: cull_cpu_shapes 0x8009bb80 calls f_8009b8a0 at 0x800a1c8c (x0 = unit + 0xd8, view, &view matrix,
// u57 & 3) and f_8009ba60 (via f_8002a5a0 / the unit pass); f_800a87a0 from f_80516bf0+0x13c (RNG), f_80984c60+0x35c
// and f_82e3dd00+0x6fc / +0x8d8 (the placement hash), f_83b2f800+0x638 / f_83b36330+0x1a88 (pass-through);
// model_world_matrix_set_full from cull_cpu_shapes 0x8009c78c..0x8009cb4c (the instance loop) and 4 others.
//
// Fields read (offset, owner):
//   member table *[[g_84cb5a08]+0xa0]: 0xc-byte entries, member i's block offset at +0xc i + 4            the engine
//   ShpShapeRes ([item+0]): +0x54 h bone, +0x5a b                                                         file
//   ShpShapeItem (0x70, [model+0x28] / [unit+0x100]): +0 res, +8 w flags (bit 0, bits 2|3), +0xc b copies,
//     +0xd b per-view, +0xe b enabled, +0xf b view stride, +0x20 slot records (0x48), +0x50 q staging, +0x58 q size
//                                                                                                         the engine
//   ShpModel (f_8009ba60 / f_8009b8a0 x0, unit + 0xd8): +0x19 b, +0x1c h count, +0x20 skeleton, +0x28 items,
//     +0x78 b bit 0                                                                                       the engine
//   ShpSkeleton: hr/port/shape_billboard_matrix.h                                                         game logic
//   ShpUnit (f_800a87a0 x0): vtable +0x1e8 (count; model_shape_item_count 0x80517330 = h[+0xf4]), +0x14 h ring,
//     +0xf4 h, +0x100 items, +0x160 per-shape dirty (0x10 each, q at +0)                                  the engine
//   ShpInstance: +0x10 ring buffer, +0x18 placement slot (+8 w the hash), +0x20 matrix out, +0x28 sphere,
//     +0x30..+0x5c the 3x4 rows, +0x60..+0x68 scale, +0x78 q dirty, +0x84 h ring index, +0x86 h flags,
//     +0x88 h ring state, +0x90 sphere out                                                                game logic
//   the seed s0 of f_800a87a0: the xorshift128 RNG g_84c9df08 (f_80516bf0) or (float)w[[actor+0x3d8]+8] * 2^-32
//                                                                                                         game logic
//
// Where hr's hand code differs (the main deliverable, see the report):
//   +0x34: hrhost/mirror_draw.cpp:479-528 never sets Instance::shape_seed (0); the zoo path has it (hr/map.cpp:715).
//   +0x00..+0x2c / +0x40: hrhost/mirror_draw.cpp:504-506 takes the full-offset (instance) split whenever
//     d.instanced (hr/mirror.cpp:612 sets it for any model with instance sets); the game writes such a model's unit
//     block through shape_world_block_write with the staging the cell split filled (DrawBridge).
//   +0x30: hr/scene_inputs.cpp:287-307 writes i30 from the draw; here b[res+0x5a] for unit shapes.
//   The billboard path: hr has no per-view billboard matrix for shapes with b[item+0xd] (hr uses the bone world).
#pragma once

#include <cstdint>

#include "port/shape_billboard_matrix.h"

namespace hr::port {

/// The block member offsets (*[[g_84cb5a08]+0xa0], entry i at +0xc i, the offset at +4)
struct ShpMemberTable {
    uint32_t off[16] = {};   // off[i] = w[table + 0xc i + 4]
};

/// A block slot record (0x48 bytes); the engine maps it to its 0x100-byte block
struct ShpSlotRecord;

/// HOOK f_800a8df0(rec): the mapped 0x100-byte block of the slot record (rec may be null: the engine's own
/// behaviour then)
uint8_t* hook_shp_slot_map(ShpSlotRecord* rec);
/// HOOK f_800a9510(rec, 0, 0x100): marks the mapped range written (flush)
void hook_shp_slot_flush(ShpSlotRecord* rec, uint64_t off, uint64_t size);
/// HOOK f_80021a00(rec): releases the mapping
void hook_shp_slot_release(ShpSlotRecord* rec);

struct ShpShapeRes {
    uint16_t h54_bone = 0;   // +0x54
    uint8_t b5a = 0;         // +0x5a: also c4 +0x30
};

struct ShpShapeItem {
    const ShpShapeRes* q00_res = nullptr;   // +0x00
    uint32_t w08_flags = 0;                 // +0x08 bit 0: has slots; bits 2|3: f_814e7dc0
    uint8_t b0c_copies = 0;                 // +0x0c
    uint8_t b0d_per_view = 0;               // +0x0d
    uint8_t b0e_enabled = 0;                // +0x0e
    uint8_t b0f_view_stride = 0;            // +0x0f
    ShpSlotRecord* q20_slots = nullptr;     // +0x20 (0x48 each)
    const uint8_t* q50_staging = nullptr;   // +0x50
    uint64_t q58_size = 0;                  // +0x58
};

/// HOOK f_814e7dc0(item, copy) (166 insns, the shape's blend / weight words; U whether it writes c4)
void hook_shape_weights_write(ShpShapeItem* item, uint32_t copy);

struct ShpModel {
    uint8_t b19_billboard = 0;                 // +0x19 (== 1: f_8009b8a0 runs)
    uint16_t h1c_count = 0;                    // +0x1c
    const ShpSkeleton* q20_skel = nullptr;     // +0x20
    ShpShapeItem* q28_items = nullptr;         // +0x28 (0x70 each)
    uint8_t b78 = 0;                           // +0x78 bit 0
};

/// The slot record of item.q20_slots[i] (the 0x48 stride is the engine's)
ShpSlotRecord* shp_slot(const ShpShapeItem& item, int64_t i);

/// f_814e86b0(item, view, m, copy)
void shape_world_block_write(ShpShapeItem& item, uint32_t view, const ShpMat44& m, uint32_t copy);

/// f_8009ba60(model, copy)
void shape_world_write_units(ShpModel& model, uint32_t copy);

/// f_8009b8a0(model, view, V, copy)
void shape_world_write_billboard(ShpModel& model, uint32_t view, const ShpMat44& v, uint32_t copy);

/// The unit of f_800a87a0
struct ShpUnit {
    bool count_is_default = true;      // vtable +0x1e8 == model_shape_item_count 0x80517330
    int32_t count_vfunc = 0;           // its result otherwise (hook value)
    uint16_t h14_ring = 0;             // +0x14 bits 0..1 the copy, 2..3 the count, 4..6 the written mask
    uint16_t hf4_count = 0;            // +0xf4
    ShpShapeItem* q100_items = nullptr;   // +0x100
    uint64_t* q160_dirty = nullptr;    // +0x160 (q at +0x10 s; here dirty[2 s])
};

/// f_800a87a0(s0, unit)
void shape_unit_seed_write(float s0, ShpUnit& unit, const ShpMemberTable& tab);

/// An instance's ring buffer ([I+0x10])
struct ShpRingBuffer;

/// HOOK: the 0x100-byte block of ring slot `slot`: [buf+0x18] + ((w[buf+0x40] + a - 1) & -a) slot, a = 0x100 when
/// the vtable +0x28 is g_84cb56e0, else that vfunc's result
uint8_t* hook_shp_ring_block(ShpRingBuffer* buf, uint32_t slot);
/// HOOK: the pool flush of one write (nvnMemoryPoolGetFlags bit 2, then g_84cadbd0 over the 0x40-aligned range)
void hook_shp_ring_flush(ShpRingBuffer* buf, uint32_t slot);

struct ShpInstance;

/// The context the identity path passes (sp+0xe8: buf, slot base, &I+0x78, &I+0x88)
struct ShpRingCtx {
    ShpRingBuffer* buf = nullptr;
    uint64_t slot_base = 0;
    uint64_t* dirty = nullptr;
    uint16_t* ring = nullptr;
};

/// HOOK f_80a3dfc0(ctx, member, src, copy): writes member `member` (0x30 bytes, the 3x4 at src) into copy `copy`
void hook_shp_ring_member_mat(ShpRingCtx& ctx, uint32_t member, const float* src, uint32_t copy);
/// HOOK f_835b2450(ctx, member, src, copy): writes member `member` (3 floats at src) into copy `copy`
void hook_shp_ring_member_vec3(ShpRingCtx& ctx, uint32_t member, const float* src, uint32_t copy);
/// HOOK (inline code 0x8082881c..0x80828e0c, not yet ported): with (ring >> 2 & 3) >= 2 and the current copy's
/// dirty bits (0x3ffff << 18 cur) in I+0x78, copies every member dirty for another copy from the current copy into it
/// and updates I+0x78
void hook_shp_instance_dirty_spread(ShpInstance& inst, const ShpMemberTable& tab);

struct ShpInstance {
    ShpRingBuffer* q10_buf = nullptr;   // +0x10
    uint32_t slot_w08_hash = 0;         // [+0x18]+8: the placement hash (murmur3 of the hash string)
    float* q20_mat = nullptr;           // +0x20 (null: a stack 3x4)
    const float* q28_sphere = nullptr;  // +0x28 (4 floats)
    float f30_rows[12] = {};            // +0x30..+0x5c: the 3x4 rows (row-major, t at +0xc / +0x1c / +0x2c)
    float f60_scale[3] = {};            // +0x60..+0x68
    uint64_t q78_dirty = 0;             // +0x78 (bit m + 18 c: member m dirty in copy c)
    uint16_t h84_index = 0;             // +0x84
    uint16_t h86_flags = 0;             // +0x86 bit 1 / 4 / 7 (identity) / 8 (offset) / 9 (sphere 2) / 10 (keep sphere)
    uint16_t h88_ring = 0;              // +0x88 bits 0..1 the copy, 2..3 the count
    float* q90_spheres = nullptr;       // +0x90 (bit 9 of +0x86: the second, +0x80 bytes)
};

/// model_world_matrix_set_full(s0 radius, I, center [unit+0x60], A [unit+0x48]+0x40 (3x4 rows), w3)
void model_world_matrix_set_full(float s0, ShpInstance& inst, const float* center, const float* a, uint32_t w3,
                                 const ShpMemberTable& tab);

/// The seed store of shape_block_lod_seed_write 0x800a9540 for one instance
void shape_instance_seed_store(ShpInstance& inst, const ShpMemberTable& tab);

}  // namespace hr::port
