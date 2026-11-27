// Verified against 0x8360aa50 .. 0x8360ab90 by line on 2026-11-27: 0 deviations fixed
// A shape's record for the env cube faces: cull_cube_record_add(set, shape, mask, lod), f_8360aa50,
// 0x8360aa50..0x8360ab90 (81 instructions). Takes a slot of the set's record buffer (the counter [set+0x208], ldadd),
// writes the 0x18-byte record and appends it to list sel = (the material nibble & 6) != 0. Returns sel, or -1 when the
// buffer is full (the counter still advances).
//
// Callers: model_cube_cull 0x8366c1d0 (bl at +0x22c). cull_cpu_shapes has an inline copy at 0x8009fd04..0x8009fde0
// (the same operations; it also devirtualizes the shape's vfunc +0x60 the same way), ported as a call in
// hr/port/ccs_cascades.cpp.
//
// Fields read (offset, owner):
//   q[set+0x208] the counter (ldadd), q[set+0x210] the buffer (w+8 the capacity, q+0x10 the records),
//   q[set+0x218 + 8·sel] the list (q+0x20 the entries, w+0x2c the counter, ldadd)          game logic (the cube manager)
//   shape+0 the vtable (+0x60), +0x08 the model, h+0x1a the material, h+0x1e bit 2, b+0x20, h+0x22, [+0x68]+0x1f8
//                                                                                          port (the shape)
//   [[[shape+8]+0x38]+8] + 0x14·h[shape+0x1a] + 0x10: the material nibble                   port (the model resource)
//   g_84cb5d88 the default shape vfunc +0x60                                               system
//
// Written: the record (+0 key, +8 mask, h+0xc 0, h+0xe, +0x10 shape), the list entry, both counters.
// U: the counters are atomic in the engine (other threads append); this port increments them plainly.
#pragma once

#include <cstdint>

#include "port/ccs_cube_types.h"

namespace hr::port {

/// f_8360aa50; lod: w3 (only its bits 0..3 are kept)
int32_t cull_cube_record_add(CcsCubeSet& set, const CcsShape& shape, uint32_t mask, uint32_t lod,
                             const CcsCubeGlobals& g);

}  // namespace hr::port
