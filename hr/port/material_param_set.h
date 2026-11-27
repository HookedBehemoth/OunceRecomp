// Verified against 0x80513400 .. 0x80513494, 0x809856a0 .. 0x80985740 by line on 2026-11-27: 0 deviations fixed
//   (f_809856a0 re-reads the 8 name bytes at x1 before every +0xe0 call; the port passes them once by value: the
//   same unless a vfunc writes the name.)
// A material float parameter set on a ModelUnit (the value store the material block writer reads).
//
//   model_unit_material_param_set  0x80513400..0x80513494  ModelUnit vfunc +0x128 (value s0, mu x0, material w1,
//                                                          param w2)
//   f_809856a0                     0x809856a0..0x80985740  (value s0, mu x0, name x1): the param of that name in
//                                                          every material of the unit, through vfuncs +0xc8, +0xe0,
//                                                          +0x128
//
// Callers: f_809856a0 from model_component_calc 0x82dfa8a0 (0x82dfc234 p_world_wind_affect_ratio, 0x82dfc2a4 the
// second wind word; model_wind_params.h); model_unit_material_param_set through the slot (docs/graphics/injection.md,
// "ModelUnit slots", +0x128: 2 callers in game-gfx).
//
// Fields read and written (owner):
//   mu+0x14 h     bits 7..9 set to the copies' mask ~(-1 << ((h >> 2) & 3)): the unit has dirty copies   engine
//   mu+0x108 q    the materials, 0x80 bytes each (used when mu+0x110 is 0)                             engine
//   mu+0x110 q    else an array of material pointers                                                     engine
//   mat+0x00 M: [M+0x60] s32 the param's block offset (< 0: not in the block), [[M+0x10]]+0x20 the
//                 records (+0x10 h the value offset)                                                     file
//   mat+0x10 q    the shared dirty mask: bit (param & 31) of word (param >> 5), when the offset >= 0     written
//   mat+0x2c b    bit 0 set with it (param_dirty_spread.h reads it)                                      written
//   mat+0x48 q    the value store: the 32-bit value at +record+0x10, always                              written
//   the vtable: +0xc8 the material count, +0xe0 (mu, material, &name) the param index or -1, +0x128 the
//   setter                                                                                               engine
//
// hr: no counterpart (hr/model.cpp material_block takes the bfres values only).
#pragma once

#include <cstdint>

#include "port/material_block.h"

namespace hr::port {

/// The ModelUnit fields the setter reads (a ModelUnit is the engine's model instance)
struct MatModelUnit {
    uint16_t h14 = 0;
    Material* q108_materials = nullptr;
    Material* const* q110_materials = nullptr;   // non-null: used instead of +0x108
    uint64_t vf128 = 0x80513400;                 // the vtable's +0x128 (the default: this port)
};

/// HOOK (virtual) ModelUnit vfunc +0xc8 (mu): the material count (w0)
int32_t hook_mu_material_count(const MatModelUnit& mu);

/// HOOK (virtual) ModelUnit vfunc +0xe0 (mu, material, &name): the param's index in that material, or -1
int32_t hook_mu_material_param_index(const MatModelUnit& mu, int32_t material, uint64_t name);

/// HOOK (virtual) ModelUnit vfunc +0x128 when it is not 0x80513400: fn(s0 value, mu, material, param)
void hook_mu_material_param_set_call(uint64_t fn, float value, MatModelUnit& mu, int32_t material, int32_t param);

/// model_unit_material_param_set 0x80513400
void model_unit_material_param_set(MatModelUnit& mu, float value, int32_t material, int32_t param);

/// f_809856a0 (name = the 8 bytes at x1, e.g. [g_84caa238] for p_world_wind_affect_ratio)
void model_unit_material_param_set_by_name(MatModelUnit& mu, float value, uint64_t name);

}  // namespace hr::port
