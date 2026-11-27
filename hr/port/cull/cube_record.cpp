// Verified against 0x8360aa50 .. 0x8360ab90 by line on 2026-11-27: 0 deviations fixed (on the literal form,
// hr/port/cube_record_add.cpp; this file is its readability pass, object code identical:
// work/handover/tools/port_neutral.py)
// cull_cube_record_add (header: port/cull/cube_record.h). B<n> are the blocks as `re fn 0x8360aa50` prints them.
#include "port/cull/cube_record.h"

namespace hr::port::cull {

int32_t cull_cube_record_add(CubeFaceSet& set, const CubeShape& shape, uint32_t mask, uint32_t lod,
                             const CubeGlobals& g) {
    // B0: the slot
    const int32_t old = *set.record_counter;                            // ldadd w9 (1), w8, [x8]
    *set.record_counter = (int32_t)((uint32_t)old + 1u);
    CubeRecordBuffer& buf = *set.record_buffer;
    const int32_t cap = buf.capacity;
    if (cap <= old) return -1;                                          // b.le -> B5
    // B1
    const int32_t idx = (uint32_t)old < (uint32_t)cap ? old : 0;        // csel lo
    CubeShadowRecord* rec = buf.records + (int64_t)idx;                 // smaddl ·0x18
    const uint64_t high = shape.unk_22;
    int32_t key;
    if (shape.vtable->key_middle == g.default_shape_key) key = shape.key_source->key_middle;   // B2
    else key = shape_key_middle(shape, 7);                              // B6
    // B3: the record
    const uint32_t low = shape.unk_20;
    rec->shape = &shape;
    rec->face_mask = mask;
    rec->unk_0c = 0;
    const uint32_t mid = low | (uint32_t)key << 8;                      // orr w8, w11, w8, lsl #8
    rec->key = high << 48 | (uint64_t)mid << 12;                        // orr x8, x10, x8, lsl #12
    const uint8_t* mat = shape.model->params->materials;
    uint32_t h = ((uint32_t)shape.unk_1e << 2) & 0x10u;
    h = (h & ~0x3c0u) | (lod & 0xfu) << 6;                              // bfi w8, w3, #6, #4
    const uint8_t nib = mat[(uint64_t)shape.material_index * kMaterialStride + 0x10];   // umaddl
    h = (h & ~0xfu) | (nib & 0xfu);                                     // bfxil w8, w10, #0, #4
    rec->lod_material = (uint16_t)h;
    // the list: the nibble reloaded
    const uint8_t nib2 = shape.model->params->materials[(uint64_t)shape.material_index * kMaterialStride + 0x10];
    const uint32_t sel = (nib2 & 6) != 0;                               // cset ne
    CubeKeyList& L = *set.key_lists[sel];
    CubeShadowRecord** entries = L.entries;
    const int32_t slot = L.count;                                       // ldadd
    L.count = (int32_t)((uint32_t)slot + 1u);
    entries[(int64_t)slot] = rec;                                       // str x9, [x11, w10, sxtw #3]
    return (int32_t)sel;                                                // B4
}

}  // namespace hr::port::cull
