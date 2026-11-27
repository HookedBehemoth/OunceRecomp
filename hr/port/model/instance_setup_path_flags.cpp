// Verified against 0x80514dbc .. 0x80514f70, 0x8051508c .. 0x80515094 by line on 2026-11-27: 2 deviations fixed ([[material]+0x88] read as [[material]+0]; the info record flags at +0 of a 2-byte struct indexed by a 0xc byte stride)
#include "port/model/instance_setup_path_flags.h"

#include <bit>

#include "port/model/setup_hooks.h"

namespace hr::port::model {

namespace {
/// [unit+0x2dc] (0x3dcccccd)
constexpr float kUnk2dc = std::bit_cast<float>(0x3dcccccdu);
}  // namespace

// ---- model_instance_setup 0x80514dbc..0x80514f70, 0x8051508c ------------------------------------------------------

/// The shape count is read once (vfunc +0x1e8 on the unit). Every item first loses kOccluderSubmeshes (& 0xffffff3e),
/// then the tests run in the engine's order (skinned, the getter, the submesh count, both options read before the
/// record, the record bit, the options, the index bound); the material is the item's +0x1a, the info record the
/// item's +0x1a when below the record count, else record 0. Then kCellOffsetOff = !record_bit9_set (stored, with
/// h[unit+0x12] bit 8, only when it changes), +0x2dc = 0.1f, and kSubmeshPaths when record_bit9_set.
void instance_setup_occluder_flags(const InstanceSetupContext& setup, ModelUnitSetup& model, ModelUnitSetup& unit,
                                   ModelInfo& info, uint32_t record_bit9_set) {
    const uint32_t bound = setup.unk_190;                                  // ldr w21 [x8+0x190]
    const int32_t count = model_shape_item_count(unit);                    // blr [[x25]+0x1e8]
    if (count >= 1) {
        const uint32_t bound3 = bound + (bound << 1);                      // add w8, w21, w21 lsl #1 (wraps)
        for (uint64_t k = 0; k != (uint32_t)count; k++) {                  // mov w28, w0; cmp x28, x20
            ShapeItemObject* item = unit.items[k];                         // [x25+0x158]
            if (item == nullptr) continue;
            item->path_flags = item->path_flags & ~ItemPathFlag::kOccluderSubmeshes;   // and w23 = -0xc2
            const UnitShapeEntry* entries = unit.shape_entries;            // x22 = [unit+0x100]
            if (entries[k].shape->skinned != 0) continue;                  // ldrb +0x5a; cbnz
            ShapeItemObject* other = model_shape_item_get_b(model, (int32_t)k);   // blr [[x19]+0x1f8]
            if (other == nullptr) continue;
            if (shape_item_vsubmesh_count(other, 0) < 2) continue;         // cmp #2; b.ge (signed)
            const uint16_t m = item->material_index;                       // ldrh +0x1a
            const UnitMaterial* material = unit.material_pointers != nullptr ? unit.material_pointers[m]
                                                                             : &unit.materials[m];
            const MaterialResource* source = material->resource->option_source;   // [[mat]+0x88]
            const uint32_t inner = material_option_bool(source, &kOptionInnerMaterial);
            const uint32_t probe = material_option_bool(source, &kOptionInnerMaterialProbe);
            const uint16_t at = item->material_index;                      // ldrh +0x1a reloaded
            const uint64_t record_index = info.record_count > at ? at : 0; // cmp w9, w8; csel hi
            ModelInfoRecord& record = info.records[record_index];          // umaddl 0xc; ldrh [+8]!
            if ((record.flags & ModelInfoRecord::kOccluderAllowed) == 0) continue;   // tbz #9
            if (((inner | probe) & 1) != 0) continue;                      // orr; tbnz #0
            if (bound3 > entries[k].shape->lods[0].unk_2c) continue;       // cmp w10, w9; b.hi (unsigned)
            item->path_flags = item->path_flags | ItemPathFlag::kOccluderSubmeshes;   // orr 0xc1
            record.flags = (uint16_t)(record.flags | ModelInfoRecord::kOccluder);     // orr #0x400
        }
    }

    // 0x80514f18..0x80514f70: x25 is the unit reloaded from [x29-0x28] in the loop
    uint32_t flags = unit.unit_flags;                                      // ldrh +0x2fc
    const uint32_t off = (flags & UnitFlag::kCellOffsetOff) == 0 ? 1u : 0u;   // cset eq
    if ((record_bit9_set & 1) != off) {                                   // cmp w10, w9; b.eq
        flags = (flags & ~(uint32_t)UnitFlag::kCellOffsetOff) | ((record_bit9_set & 1) != 0 ? 0u : UnitFlag::kCellOffsetOff);
        unit.unit_flags = (uint16_t)flags;                                 // strh +0x2fc
        unit.unk_12 = (uint16_t)(unit.unk_12 | 0x100);                     // strh +0x12 (bit 8)
    }
    unit.unk_2dc = kUnk2dc;                                                // str +0x2dc
    if ((record_bit9_set & 1) != 0)                                       // tbnz w11, #0 -> 0x8051508c
        unit.unit_flags = (uint16_t)(flags | UnitFlag::kSubmeshPaths);     // orr w8 #0x400 (w8 as computed above)
}

}  // namespace hr::port::model
