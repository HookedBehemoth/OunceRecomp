// Verified against 0x8051f560 .. 0x805203e0 (and f_80d12740 0x80d12740 .. 0x80d12820) by line on 2026-11-27: 2
// deviations fixed
//
// Translation unit: 0x8051f560..0x805203e0, model_shape_pass_bits_build 0x8051f560..0x8052039c (908 instructions)
// and its neighbour param_type_size 0x805203a0..0x805203e0 (f_805203a0, 17 instructions). Likely original unit (I):
// the model unit's material set (with model_shape_flags_from_material 0x80518380 and model_variant_flag_set
// 0x80518e00 a little before it).
//
// Callers: cull_cpu_shapes 0x8009bb80 (+0xee4, when the set's kMaterialSetRebuild is set: render/cull_cpu_shapes.cpp),
// f_80513080 (+0x38, after model_instance_setup), f_80518f70 (+0x128), f_835c1300 (+0x24).
//
// Inputs (owner): the set's materials' state / flags / class / cascade mask and the view entries' flags (port:
// model_shape_flags_from_material, model_variant_flag_set, model_cascade_mask_build); the set's cascade_mask_any
// (model_cascade_mask_build); the unit's materials' view parameter (file values, game writes); the shape items.
#pragma once

#include <cstdint>

#include "port/model/pass_bits_types.h"

namespace hr::port::model {

// ---- hooks (virtual calls that are not the default) ----------------------------------------------------------------

/// [[unit]+0x190](unit, material, view) when it is not kUnitViewParamDefault: the view parameter (s0)
float call_unit_view_param(uint64_t fn, PassUnit& unit, int32_t material, int32_t view);
/// [[unit]+0x1e8](unit) (any fn, also the default kUnitShapeCountDefault): the shape item count (w0)
int32_t call_unit_shape_count(uint64_t fn, PassUnit& unit);
/// [[unit]+0x1f0](unit, i) (any fn, also the default kUnitShapeGetDefault): shape item i, or null
PassShape* call_unit_shape_get(uint64_t fn, PassUnit& unit, int32_t i);

// ---- the functions -------------------------------------------------------------------------------------------------

/// param_type_size 0x805203a0 (f_805203a0): a shader parameter type's value size in bytes. Types 0..15: one vector
/// of (type & 3) + 1 words; 0x10..0x1b: the matrices, (((type - 0x10) >> 2) + 2) rows of 16 bytes; 0x1c..0x1e: the
/// table g_83e7fcb0 (0x18, 0x30, 0x18: srt2d, srt3d, texsrt). A type byte 0x1f..0xff reads the rodata past the table's
/// three entries; the port returns those fixed words (from image.bin). Above 0xff (not reached: the callers pass a
/// byte) the port returns 0.
uint64_t param_type_size(uint32_t type);

/// f_80d12740, the unit's default vfunc +0x190 (unit, material, view) as model_shape_pass_bits_build inlines it
/// (0x8051f834..0x8051f8d8): the material's view parameter, the float of component view (component 0 when view is at or
/// past the parameter's word count, signed compare; a negative view reads before the value as f_80d12740 does) of the shading's cached parameter ShadingParamCache::view_param; 1.0 when the
/// shading has none. What the parameter is called is unknown (U).
float unit_view_param_default(const PassUnit& unit, int32_t material, int32_t view);

/// model_shape_pass_bits_build 0x8051f560 (set, unit). The material set's summaries (summary, pass_flags_any,
/// cull_bits) from scratch; for each material that asks for it (MaterialFlag::kRebuild, then cleared) its pass bits
/// by its state class, then each view entry's draw flags, cast byte and pass bits from the material, the entry's flags
/// and the unit's view parameter, and the kind bits of the material's shapes with their models' view caches marked.
/// The cast byte is (cascade_mask_any & 0xf & the material's cascade mask) | kCascades when the entry's flags have
/// kCastMask (classes 0/1 always, classes 2..5 with MaterialState::kCasterClassBit), else kStaticCast or 0.
void model_shape_pass_bits_build(PassMaterialSet& set, PassUnit& unit);

}  // namespace hr::port::model
