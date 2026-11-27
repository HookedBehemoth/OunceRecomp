// Verified against 0x809856a0 .. 0x80985740 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/material_param_set.cpp; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//   (the engine re-reads the 8 name bytes at x1 before every +0xe0 call; the port passes them once by value: the same
//   unless a vfunc writes the name.)
//
// Translation unit: 0x809856a0..0x80985740, one function (no ported neighbour: the next, the instance LOD's unit, is
// far). Likely original unit (I): a model helper of the game's component layer (it is called from
// model_component_calc).
//
// A named material parameter set on every material of a model unit that has it: for each material the unit's
// virtual functions give the parameter's index (or -1), and the unit's setter (vtable +0x128, normally
// model_unit_material_param_set) writes it.
//
// Callers: model_component_calc 0x82dfa8a0 (0x82dfc234 p_world_wind_affect_ratio, 0x82dfc2a4 the second wind word;
// model/wind_params.h). The vtable: +0xc8 the material count, +0xe0 (mu, material, &name) the param index or -1,
// +0x128 the setter (engine).
#pragma once

#include <cstdint>

#include "port/model/types.h"

namespace hr::port::model {

/// The integration (virtual): ModelUnit vfunc +0xc8 (mu), the material count (w0)
int32_t unit_material_count(const ModelUnit& mu);

/// The integration (virtual): ModelUnit vfunc +0xe0 (mu, material, &name), the param's index in that material, or
/// kNoParam
int32_t unit_material_param_index(const ModelUnit& mu, int32_t material, uint64_t name);

/// unit_material_param_index's "the material has no such parameter"
constexpr int32_t kNoParam = -1;

/// The integration (virtual): ModelUnit vfunc +0x128 when it is not model_unit_material_param_set:
/// fn(s0 value, mu, material, param)
void call_unit_material_param_set(uint64_t fn, float value, ModelUnit& mu, int32_t material, int32_t param);

/// model_unit_material_param_set_by_name 0x809856a0 (s0 value, mu x0, name = the 8 bytes at x1, e.g.
/// [g_84caa238] for p_world_wind_affect_ratio)
void model_unit_material_param_set_by_name(ModelUnit& mu, float value, uint64_t name);

}  // namespace hr::port::model
