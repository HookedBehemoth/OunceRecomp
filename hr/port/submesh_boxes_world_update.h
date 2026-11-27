// Verified against 0x800acd20 .. 0x800acf98 by line on 2026-11-27: 0 deviations fixed, 0 listed
//
// One LOD's submesh boxes in world space: submesh_boxes_world_update(entry, matrix buffer, lod),
// 0x800acd20..0x800acf98 (158 instructions, a leaf).
//
// Callers: 8 bl, among them cull_cpu_shapes 0x8009cad0 (the model's shape list) and 0x8009d5bc (the linked shapes),
// once per LOD k < b[res+0x5b] (hr/port/ccs_entry.cpp).
//
// What it does (C): for a rigid shape (b[res+0x5a] == 0) with a box array [entry+0x40]: o = the sum of h[res+0x18 +
// 0x38·j + 0x34] for j < lod (0 when lod < 1); n = h[res+0x18 + 0x38·lod + 0x34]; for each j < n the source box
// [res+0x38] + 0x18·(o + lod + j) (o + lod: the source array is indexed with the LOD number added, 0x800ace1c) through
// the matrix h[res+0x54]: centre c' = fma(col2, z, fma(col1, y, col0 · x)) + col3, extent e' = |col2| · ez +
// (|col0| · ex + |col1| · ey), into [entry+0x40] + 0x20·(o + j) as (c' - e', c' + e'), 4 lanes each.
//
// Fields read (offset, owner):
//   entry+0x00 res, entry+0x40 the boxes out                              port / game logic (the shape entry)
//   res+0x18 the LOD records (h+0x34), res+0x38 the source boxes, h[res+0x54], b[res+0x5a]   file (the shape resource)
//   mb+0x20 the matrices                                                  game logic (the model's matrix buffer)
//
// hr/ (read only) has no port of this function (docs/graphics/shadows.md "Recipe: per-submesh selection" is its prose).
#pragma once

#include <cstdint>

#include "port/shape_sphere_world_update.h"

namespace hr::port::ccs {

/// submesh_boxes_world_update 0x800acd20 (w2 = lod, read signed)
void submesh_boxes_world_update(const ShapeEntry& entry, const MatrixBuffer& mb, int32_t lod);

}  // namespace hr::port::ccs
