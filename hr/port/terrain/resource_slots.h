// Verified against 0x80a36390..0x80a364dc, 0x80a364e0..0x80a366b0, 0x80a35250..0x80a35274 and 0x808fa260..0x808fa29c
// by line on 2026-11-27: 0 deviations fixed (the allocator comment corrected). Tested by emulation:
// hr/port/tests/terrain_resource_slots.
//
// Which tscb file type lands in which node resource slot. Ports: f_80a36390 (84 instructions: the scene's texture
// descriptor list, get or add by kind), f_80a364e0 (117: one node's resources from its area's file records: the slot
// mask and the packed array), and the kind rule both callers inline (tera_scene_load_tscb 0x80a35250..0x80a35274 for
// the scene's file types, f_808fa230 0x808fa260..0x808fa270 for an area's file records).
//
// The chain (C from the code):
//   1. A file type word t (tscb file type record +0x00; area file record +0x00) has the kind
//      rotl8((t >> 8) & 0xff, 3) (byte +1 of the record, `b >> 5 | b << 3`). Kind 7 (t byte 1 = 0xe0) is "none": the
//      loader makes no descriptor for it (0x80a35274) and the default descriptor ([g_84cac5c8] = g_84eb0920, kind 7,
//      slot 0xff: f_81145ff0) gives no resource (f_808fa230 0x808fa29c).
//   2. tera_scene_load_tscb returns the old descriptors to the free list and sets the count to 0 (0x80a351e4..
//      0x80a35224), then per file type record in the tscb's order (header +0x30 count, +0x70 offset table) gets or adds
//      the descriptor of its kind (f_80a36390). An added descriptor's slot byte (+1) is the list count before the add,
//      so a kind's slot is the order of its first record among the kinds not 7.
//   3. Per area (header +0x38 / +0x78), f_80a36910 gives the node, and f_80a364e0 runs over the area's file records
//      (+0x20 count, +0x68 table) through the callback f_808fa230 (vtable 0x84c77808): a resource of the record's
//      kind (resource +0x10 = the descriptor's kind byte), or none. Each resource sets bit i of node +0x0c, i the
//      descriptor's index in the list (its slot), and the node's array (+0x10, count(mask) + 1 entries, the last 0)
//      holds them in slot order. A reader takes slot s as resources[popcount(mask & ~(-1 << s))].
//
// U (not reached by the port's callers): a list count < 0 or past 16 (the stack array of f_80a364e0 is 16 entries;
// slot >= 16 writes over its frame), a resource whose kind has no descriptor (index -1: a store below the stack array
// and bit 31), an empty free list in f_80a36390 (a store through null), no allocator object in f_80a364e0 (node +0x10
// = null, then the 0 end store goes through null).
#pragma once

#include <cstdint>

namespace hr::port::terrain {

/// The kind of a tscb file type word: byte 1 rotated left by 3 (7: none)
inline uint8_t tera_file_type_kind(uint32_t type) {
    const uint32_t b = (type >> 8) & 0xffu;
    return (uint8_t)((b >> 5) | (b << 3));
}

/// The scene's texture descriptor list (scene +0x80; the drawer's texture list S+0x80 / +0x88 is the same list)
struct TeraDescriptorList {
    int32_t count;                     // +0x00 (ldrsw)
    int32_t capacity;                  // +0x04
    uint8_t** items;                   // +0x08 (descriptor pointers; byte +0 the kind, +1 the slot)
    uint8_t* free_list;                // +0x10 (a free descriptor's +0 holds the next)
};

/// f_80a36390: the descriptor of `kind`, else a new one from the free list (its slot byte the count before the add,
/// its fields reset; appended when count < capacity), else null when the list is full
uint8_t* tera_descriptor_get_or_add(TeraDescriptorList* list, uint8_t kind);

/// The node fields f_80a364e0 writes
struct TeraNodeResourceSlots {
    uint8_t unk_00[0xc];
    uint32_t resource_mask;            // +0x0c
    const void** resources;            // +0x10
};

struct TeraNodeResourceHooks {
    /// the callback object's vfunc +0 (f_808fa230 for the loader): the resource of record i, or null
    virtual const void* resource(int32_t i) = 0;
    /// the allocation of `bytes` (8 x count(mask) + 8, 32-bit) at alignment 8 (0x80a365d8..0x80a366a8):
    /// [g_84e9f498] == 0: heap_aligned_alloc(8, bytes); else obj->vfunc[+0x30](obj, bytes, 8), obj the allocator
    /// argument, or when that is null the object at [tls + 0x88] (tls = os_get_tls_value([[g_84cb4890] + 0x48])), or at
    /// [[g_84e9f498] + 8] when tls is 0; that object null: no call, the array is null
    virtual const void** alloc(uint32_t bytes) = 0;
    virtual ~TeraNodeResourceHooks() = default;
};

/// f_80a364e0 (node, allocator, n, list, callback): the resources of records 0 .. n-1 by slot into the node
void tera_node_resources_set(TeraNodeResourceSlots* node, uint32_t n, const TeraDescriptorList* list,
                             TeraNodeResourceHooks& h);

}  // namespace hr::port::terrain
