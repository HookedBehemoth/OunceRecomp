// Verified against model_instance_setup 0x805134c0, its entry 0x805134c0..0x80513980 (with the out-of-line blocks
// 0x80515808..0x805159e4, 0x80515c40..0x80515d70 and the guard 0x805162dc..), and f_80519aa0 0x80519aa0 (138
// instructions, 0x80519aa0..0x80519cc4, whole) by line on 2026-11-27: 0 deviations fixed. Differential test:
// tests/instance_setup_entry (the entry, and f_80519aa0 alone for any n).
//
// The entry of model_instance_setup (x1 = the unit), before the extent flag (model/instance_setup_options.h), in order:
//   1. The unit's vfunc +0 with the type g_84ca3478 (an RTTI cast; the type built once under the guard g_84ca3480):
//      non-null returns from model_instance_setup at once (0x8051506c).
//   2. model_unit_actor_info_flags 0x80511b90 (Q = [[unit+0x78]+0x18], unit): the ActorInfo row's flags (game data).
//   3. f_80519aa0 (unit, 2), (unit, 3), (unit, 20): MaterialSetEntry::state bits 2, 3, 20 from the material's option
//      bytes (shading+0x88: +0x160 bits 4 and 5, +0x209 bit 4).
//   4. For each material m and view v: model_variant_flag_set(set, m, 0, vfunc +0x238(unit, m, 0, v) & 1, v); the
//      view count (vfunc +0x228) is called again after each view.
//   5. model_variant_flag_set(set, i, 4, 1, every view) for each material of the set (+0x1c read once).
//   6. MaterialSetEntry::flags bits 6..17 (MaterialFlag::kPassFirstBit..kPassLastBit), then pass_flags bits 0..6:
//      one pass over the materials per bit, each set bit cleared with the set's kMaterialSetRebuild and the
//      material's MaterialFlag::kRebuild set. An empty set ends the entry (b to 0x80513984).
//
// f_80519aa0 (unit, n): for each material (vfunc +0xc8 the count, called once) state bit n (n & 31 for the mask)
// takes the material's option value; when it changes the set gets kMaterialSetRebuild and the material kRebuild.
// The value comes from the unit's vfunc +0x230 when it is not the default f_835b9f70; the default (inlined) reads the
// option byte by n (switch table g_83f782a1, n <= 24); n = 24 only clears; the other n keep the bit.
//
// Callers of f_80519aa0: model_instance_setup only (0x8051354c, 0x80513558, 0x80513564).
#pragma once

#include <cstdint>

#include "port/model/pass_bits_types.h"

namespace hr::port::model {

// ---- hooks (integration-defined) --------------------------------------------------------------------------------

/// The unit's vfunc +0 with the type g_84ca3478: true when the cast gives non-null (model_instance_setup returns)
bool instance_setup_skip_unit(PassUnit& unit);
/// model_unit_actor_info_flags 0x80511b90 (Q = [[unit+0x78]+0x18], unit): the ActorInfo row's bits into Q+0x88
void model_unit_actor_info_flags(PassUnit& unit);
/// The unit's vfunc +0xc8: the material count
int32_t pass_unit_material_count(PassUnit& unit);
/// The unit's vfunc +0x228: the view count
int32_t pass_unit_view_count(PassUnit& unit);
/// The unit's vfunc +0x238 (unit, material, 0, view): bit 0 the value of variant flag 0
uint32_t pass_unit_variant_value(PassUnit& unit, int32_t material, int32_t zero, int32_t view);
/// The unit's vfunc +0x230 (unit, material, n) when it is not kUnitMaterialFlagDefault: bit 0 the value
uint32_t call_unit_material_flag(uint64_t fn, PassUnit& unit, int32_t material, uint32_t n);

// ---- the functions -----------------------------------------------------------------------------------------------

/// f_80519aa0 0x80519aa0 (unit, n): MaterialSetEntry::state bit n from the materials' options
void model_material_state_option_sync(PassUnit& unit, uint32_t n);

/// The default option value of f_80519aa0 for n <= 24 except 24 (0x80519b48..0x80519cc4): the bit, or -1 for the n
/// that keep the state bit (5, 6, 9, 11, 14, 21..23)
int32_t material_option_value(const ShadingParamCache& o, uint32_t n);

/// model_instance_setup 0x805134c0..0x80513980: false when step 1 returns from model_instance_setup
bool instance_setup_entry(PassUnit& unit);

}  // namespace hr::port::model
