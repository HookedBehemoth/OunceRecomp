// Verified against 0x801e9390 .. 0x801e93d4 by line on 2026-11-27: 0 deviations fixed
//
// Translation unit: 0x801e9390..0x801e93d4, shape_item_submesh_count (a single small function far from the model
// unit's code; likely original unit (I): the shape item base class).
//
// The shape items' vfunc +0x30 default (both ModelUnit item classes): a LOD's submesh count. model_unit_init
// 0x8051ce20 and model_instance_setup 0x80514e4c take PathFlag kSubmeshesA only when LOD 0 has two or more.
#pragma once

#include <cstdint>

#include "port/model/shape_item_setup_types.h"

namespace hr::port::model {

/// shape_item_submesh_count 0x801e9390 (item, lod): 1 when the shape has no LOD meshes, else h[mesh(lod)+0x34]
int32_t shape_item_submesh_count(const ShapeItemObject& item, int32_t lod);

}  // namespace hr::port::model
