// Verified against 0x814e86b0 .. 0x814e8794 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/shape_block.cpp; this file is its readability pass, object code identical:
//   work/handover/tools/port_neutral.py)
//
// Translation unit: 0x814e86b0..0x814e8794, one function (the nearest ported neighbour, draw_run_list_intersect
// 0x814e6dc0, lies 13 functions before; f_814e7dc0, the shape's weight words, sits between). Likely original unit (I):
// the engine's shape object (gsys::ModelShape or the like: its per-copy c4 block).
//
// One unit shape's c4 (gsys_shape) block copy: the world rows (+0x00..+0x2c, rows 0..2 of a 4x4 column-major
// matrix), +0x30 (a byte of the shape resource) and the world offset words from the item's staging (+0x40..). The
// slot is the copy's, or the view's copy's for a per-view shape (billboards).
//
// Callers: shape_world_write_units 0x8009ba60 and shape_world_write_billboard 0x8009b8a0 (render/cull_cpu_shapes.h).
// Fields read (block/types.h): ShapeItem (engine), ShapeRes (file).
//
// Where hr's hand code differs: hrhost/mirror_draw.cpp:504-506 takes the full-offset (instance) split whenever
// d.instanced (hr/mirror.cpp:612 sets it for any model with instance sets); the game writes such a model's unit
// block through this function with the staging the cell split filled (DrawBridge). hr/scene_inputs.cpp:287-307
// writes +0x30 from the draw; here it is b[res+0x5a].
#pragma once

#include <cstdint>

#include "port/block/types.h"

namespace hr::port::block {

/// shape_world_block_write 0x814e86b0 (item, view, 4x4 column-major m, copy)
void shape_world_block_write(ShapeItem& item, uint32_t view, const Mat44& m, uint32_t copy);

}  // namespace hr::port::block
