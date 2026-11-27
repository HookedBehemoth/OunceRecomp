// Verified against 0x80514dbc .. 0x80514f70, 0x8051508c .. 0x80515094 by line on 2026-11-27: 2 deviations fixed ([[material]+0x88] read as [[material]+0]; the info record flags at +0 of a 2-byte struct indexed by a 0xc byte stride)
//
// A fragment of model_instance_setup 0x805134c0 (3303 instructions, mostly material option overrides; not ported
// whole): 0x80514dbc..0x80514f70 and 0x8051508c, which write the shape items' occluder path flags (ItemPathFlag
// kOccluderSubmeshes = bits 0, 6, 7), the model info records' bit 10, and the unit flags kCellOffsetOff and
// kSubmeshPaths (h+0x2fc bits 7, 10) and +0x2dc. It runs after the material loop that decides `record_bit9_set`
// ([sp+0x20] bit 0, set at 0x80514ba0 / 0x8051528c when a material's info record takes bit 9 under material
// option conditions; not ported, so an input here).
//
// An item becomes an occluder with submesh paths when its shape is not skinned, the model's second per-shape getter
// (vfunc +0x1f8) gives an item whose LOD 0 has two or more submeshes, the item's material has neither
// o_inner_material nor o_inner_material_probe, its info record has bit 9, and 3 x the setup's +0x190 is at most
// LOD 0's +0x2c. All but the setup word, bit 9 and the getter are file data (the bfres shape and material).
//
// Bounds (C): the fragment is entered at 0x80514dbc from the three exits of the preceding material-record loop
// (0x80514d20, 0x80514d54, 0x80514db8); 0x8051508c is reached only from the tbnz at 0x80514f70 and branches back to
// 0x80514f74. x25 is the unit (the ModelUnit cast of x19 stored at [x29-0x28], reloaded each iteration), [x29-0x40]
// the info record (x28 = [[model+0x78]+0x18] at 0x80513538).
//
// Left out after the fragment (0x80514f74..0x80515084), which can change its outputs downstream (C):
//   - [sp+0xc] bit 0: f_80c55150 (unit, 3, setup+0x1a0, 0) (model/view_param_set.h: writes no SI+0x54, h+0x2fc); [sp+0x10] bit 0: setup+0x230 into [unit+0x40]+0xd8 and
//     per-item writes (+0x14, +0x16) via 0x80515de4. Neither writes SI+0x54, the record bit 10, h+0x2fc or +0x2dc
//     in the lines read (U whether their callees do).
//   - The scene overrides keyed on [[unit+0xd8]+0x60]+0x3dc (hash) and +0x3d0 (name): "Land_TempleOfTime_Inside_A_01"
//     clears SI+0x54 bit 7 (kOccluder) on every item (0x80515fb0..0x80515fec); "Land_Gerudo_FortressRoom_A_01"
//     (0x80516454..) and "Land_ShadowTemple_Room_A_14" (0x80516588..) clear bit 7 on items whose SR+0x68c hash /
//     +0x680 name matches listed shapes; "Obj_Gerudo_SwitchShutter_A_05" clears h[unit+0x10] bit 4 (0x8051656c).
//   - model_cascade_mask_build 0x805100d0 (when [sp+0x48]+0xe20 bit 1), model_lod_table_write 0x80516d50 (model/lod_table_write.h:
//     writes Q+0x34 and the view tables only) and f_80513080 (U whether they touch these outputs).
// A caller of this port must apply the scene overrides after it to match the engine.
#pragma once

#include <cstdint>

#include "port/model/shape_item_init.h"
#include "port/model/shape_item_setup_types.h"

namespace hr::port::model {

/// model_instance_setup's x0 (only +0x190 read here)
struct InstanceSetupContext {
    uint32_t unk_190 = 0;                         // +0x190: x 3 is compared with LOD 0's +0x2c (meaning unknown)
};

/// A model info record ([[model+0x78]+0x18] records, 0xc bytes each; laid out as the engine's, the records are
/// indexed as an array)
struct ModelInfoRecord {
    uint8_t unk_0[8] = {};                        // +0x00..+0x07: not read here
    uint16_t flags = 0;                           // +0x08: see the constants
    uint8_t unk_a[2] = {};                        // +0x0a..+0x0b: not read here
    static constexpr uint16_t kOccluderAllowed = 1u << 9;   // set by the material loop (0x80514ba0 path)
    static constexpr uint16_t kOccluder = 1u << 10;          // set here with the item's kOccluderSubmeshes
};

/// [[model+0x78]+0x18]: the model's info (model_unit_actor_info_flags' x0)
struct ModelInfo {
    uint32_t record_count = 0;                    // +0x10
    ModelInfoRecord* records = nullptr;           // +0x18
};

constexpr uint64_t kModelInfoRecordStride = 0xc;
static_assert(sizeof(ModelInfoRecord) == kModelInfoRecordStride);

/// The option names [g_84ca9ff8] / [g_84caa008] (static inits sinit_opt_name_inner_material 0x831eebe0 /
/// sinit_opt_name_inner_probe 0x831eec40)
inline constexpr OptionName kOptionInnerMaterial = {"o_inner_material", 0x10};
inline constexpr OptionName kOptionInnerMaterialProbe = {"o_inner_material_probe", 0x16};

/// model_instance_setup 0x80514dbc..0x80514f70, 0x8051508c (setup x0, model x19, unit = its ModelUnit cast x25,
/// info = [[model+0x78]+0x18] x28, record_bit9_set = [sp+0x20] bit 0)
void instance_setup_occluder_flags(const InstanceSetupContext& setup, ModelUnitSetup& model, ModelUnitSetup& unit,
                                   ModelInfo& info, uint32_t record_bit9_set);

}  // namespace hr::port::model
