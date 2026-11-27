// Verified against 0x8044de80 .. 0x8044e00c by line on 2026-11-27: 1 deviation fixed (see draw/shape_draw_state.h)
// shape_draw_state_set 0x8044de80; the overview is in draw/shape_draw_state.h. The B<n> names are the blocks
// `tools/re/re --game games/oot fn 0x8044de80` prints.
#include "port/draw/shape_draw_state.h"

#include <cstring>

namespace hr::port::draw {

uint32_t crc32cx(uint32_t crc, uint64_t value) {
    for (int i = 0; i < 64; i++) {
        const uint32_t bit = (crc ^ (uint32_t)(value >> i)) & 1u;
        crc = (crc >> 1) ^ (bit ? 0x82f63b78u : 0u);
    }
    return crc;
}

/// Phases: the geometry mode (0, then 1 or 2 from the owner chain's bytes), the mesh kind from the first program, the
/// handle release, the local object, then the 23 slots' state keys.
void shape_draw_state_set(ShapeDrawResource& sr, const ShapeMaterial& material, const ShapeDrawGlobals& globals) {
    // B0..B3, B12..B14 (0x8044de98..0x8044decc, 0x8044dfd8..0x8044dfe8)
    // [x0+0x18] is slot 0's program word: geometry_source is that word seen as its record, null when it is 0
    const GeometryModeSource* src = sr.slots[0].program != 0 ? sr.geometry_source : nullptr;   // ldr x8, [x0, #0x18]
    sr.geometry_mode = ShapeGeometryMode::kNone;                         // strb wzr, [x0, #0x69e]
    if (src != nullptr && src->owner != nullptr) {
        const GeometryModeBytes* b = src->owner->bytes;
        if (b->unk_06 != GeometryModeBytes::kNone) sr.geometry_mode = ShapeGeometryMode::kFromByte6;
        else if (b->unk_07 != GeometryModeBytes::kNone) sr.geometry_mode = ShapeGeometryMode::kFromByte7;
    }
    // B4, B5 (0x8044ded0..0x8044def0): the mesh kind
    if (!(material.program_count < 1)) {                                 // cmp w8, #1; b.lt
        const uint32_t w = material.programs[0]->mesh_kind_word;
        sr.mesh_kind = (MeshKind)(uint8_t)(w < kMeshKindLimit ? w : 0u); // csel lo; strb
    }
    // B6, B15 (0x8044def4..0x8044defc, 0x8044dfec..0x8044e00c): the handle
    if (sr.handle != ShapeDrawResource::kNoHandle) {                     // cmn w8, #1; b.ne
        shape_handle_release(&sr.handle);
        sr.handle = ShapeDrawResource::kNoHandle;
    }
    // B7 (0x8044df00..0x8044df28): the local object (sp+8 .. sp+0x150)
    uint8_t local[0x148];
    std::memset(local, 0, 0xba);                                         // libc_memset(sp+8, 0, 0xba)
    const uint64_t vtable_word = globals.local_vtable_base + 0x10;
    std::memcpy(local + 0xc0, &vtable_word, 8);                          // str x8, [sp, #0xc8]
    shape_draw_state_local_init(local + 0xc8);                           // f_802a2bf0(sp+0xd0)
    // B7 (0x8044df2c..0x8044df80): the mode nibble
    const uint32_t seed = 0xffffffffu;                                   // mov w8, #-1
    sr.handle = (int32_t)seed;                                           // str w8, [x19, #0x6a8]
    const uint8_t mode = sr.geometry_mode;                               // ldrb w11, [x19, #0x69e] (re-read)
    const uint32_t geometry = mode == ShapeGeometryMode::kFromByte6 ? 0u
                              : (mode == ShapeGeometryMode::kFromByte7 ? StateKey::kGeometryFromByte7 : StateKey::kGeometryNone);
    uint32_t bits = (material.unk_15a & kMaterial15aMask) == 1 ? 0u : StateKey::kMaterial15a;
    if ((material.unk_158 & kMaterial158Mask) == 1) bits = bits + 1;     // cinc
    const uint32_t key = (bits | geometry) << StateKey::kModeShift;      // orr; lsl #0x14
    // B8..B10 (0x8044df84..0x8044dfc0): the slots
    for (int u = 0; u < render::kShapeSlotCount; u++) {
        ShapeStateSlot& s = sr.slots[u];
        const uint64_t program = s.program;                              // ldur x12, [x10, #-0x20]
        s.state_key = key;                                               // str w9, [x10]
        if (program == 0) continue;
        uint32_t k = ~crc32cx(seed, s.program_object);                   // crc32cx; mvn
        k = (k & StateKey::kProgramHashMask) << StateKey::kProgramHashShift;   // ubfiz #7, #0xd
        k = k | key;
        s.state_key = k;                                                 // str w12, [x10]
        s.state_key = (sr.name_hash & StateKey::kNameHashMask) | k;      // ldr w13, [x19, #0x6b0] (re-read); str
    }
}

}  // namespace hr::port::draw
