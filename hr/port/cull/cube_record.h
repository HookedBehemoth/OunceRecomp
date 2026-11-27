// Verified against 0x8360aa50 .. 0x8360ab90 by line on 2026-11-27: 0 deviations fixed (on the literal form,
// hr/port/cube_record_add.{h,cpp}; this file is its readability pass, object code identical:
// work/handover/tools/port_neutral.py)
// Span 0x8360aa50..0x8360ab90 (cull_cube_record_add, 81 instructions). Unit (I): the env cube faces' model cull, with
// model_cube_cull 0x8366c1d0 (cull/visible_list.cpp), its only out-of-line caller.
//
// A shape's record for the env cube faces. It takes a slot of the set's record buffer (the counter
// CubeFaceSet::record_counter, ldadd in the engine), writes the 0x18-byte CubeShadowRecord and appends it to the key
// list sel = (the material nibble & 6) != 0. cull_cpu_shapes has an inline copy at 0x8009fd04..0x8009fde0 (the same
// operations, the shape's key vfunc devirtualized the same way), ported as a call in render/cull_cpu_shapes.cpp.
//
// Fields read (owner): the set's counter, buffer and lists (game logic, the cube manager); the shape and its model's
// material table (port). Written: the record, the list entry, both counters.
// U: the counters are atomic in the engine (other threads append); this port increments them plainly.
#pragma once

#include <cstdint>

#include "port/cull/types.h"

namespace hr::port::cull {

/// cull_cube_record_add 0x8360aa50: the record of shape for the faces in mask at LOD lod (only its bits 0..3 are
/// kept), appended to its key list. Returns the list (0 or 1), or -1 when the record buffer is full (the counter
/// still advances). The key is the shape's high field << 48 | (its low field | the key middle << 8) << 12.
int32_t cull_cube_record_add(CubeFaceSet& set, const CubeShape& shape, uint32_t mask, uint32_t lod,
                             const CubeGlobals& g);

}  // namespace hr::port::cull
