// Verified against 0x80513400 .. 0x80513494 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/material_param_set.cpp; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// Translation unit: 0x80513400..0x80513494, one function (the nearest ported neighbour, model_scene_b08_shapes_add
// 0x8051a860, lies 38 functions on). Likely original unit (I): the engine's ModelUnit class (gsys::ModelUnit), whose
// vtable +0x128 slot this is.
//
// A material float parameter set on a model unit: the value goes into the material's value store, and when the
// parameter lives in the uniform block its bit is set in the material's shared dirty mask, so the next copy writes
// (render/cull_cpu_shapes.h, ubo_material_copy_write) spread it into every copy. The unit marks all its copies as
// having dirty materials.
//
// Callers: model_unit_material_param_set_by_name 0x809856a0 (model/material_param_by_name.h) through the slot;
// 2 callers in game-gfx (docs/graphics/injection.md, "ModelUnit slots", +0x128). Fields (owner): ModelUnit
// (model/types.h, engine); the material's shading (file), its dirty state and value store (written here).
// hr: no counterpart (hr/model.cpp material_block takes the bfres values only).
#pragma once

#include <cstdint>

#include "port/model/types.h"

namespace hr::port::model {

/// model_unit_material_param_set 0x80513400 (value s0, mu x0, material w1, param w2)
void model_unit_material_param_set(ModelUnit& mu, float value, int32_t material, int32_t param);

}  // namespace hr::port::model
