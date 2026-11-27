// UNVERIFIED: not yet verified line by line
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
#pragma once

#include <cstdint>

#include "port/model/shape_item_init.h"
#include "port/model/shape_item_setup_types.h"

namespace hr::port::model {

/// model_instance_setup's x0 (only +0x190 read here)
struct InstanceSetupContext {
    uint32_t unk_190 = 0;                         // +0x190: x 3 is compared with LOD 0's +0x2c (meaning unknown)
};

/// A model info record ([[model+0x78]+0x18] records, 0xc bytes each)
struct ModelInfoRecord {
    uint16_t flags = 0;                           // +0x08: see the constants
    static constexpr uint16_t kOccluderAllowed = 1u << 9;   // set by the material loop (0x80514ba0 path)
    static constexpr uint16_t kOccluder = 1u << 10;          // set here with the item's kOccluderSubmeshes
};

/// [[model+0x78]+0x18]: the model's info (model_unit_actor_info_flags' x0)
struct ModelInfo {
    uint32_t record_count = 0;                    // +0x10
    ModelInfoRecord* records = nullptr;           // +0x18
};

constexpr uint64_t kModelInfoRecordStride = 0xc;

/// The option names [g_84ca9ff8] / [g_84caa008] (static inits sinit_opt_name_inner_material 0x831eebe0 /
/// sinit_opt_name_inner_probe 0x831eec40)
inline constexpr OptionName kOptionInnerMaterial = {"o_inner_material", 0x10};
inline constexpr OptionName kOptionInnerMaterialProbe = {"o_inner_material_probe", 0x16};

/// model_instance_setup 0x80514dbc..0x80514f70, 0x8051508c (setup x0, model x19, unit = its ModelUnit cast x25,
/// info = [[model+0x78]+0x18] x28, record_bit9_set = [sp+0x20] bit 0)
void instance_setup_occluder_flags(const InstanceSetupContext& setup, ModelUnitSetup& model, ModelUnitSetup& unit,
                                   ModelInfo& info, uint32_t record_bit9_set);

}  // namespace hr::port::model
