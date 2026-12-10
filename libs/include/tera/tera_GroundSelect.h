#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "tera/tera_Node.h"

namespace tera {

/// Selects visible ground patches for one view: walks the terrain quadtree,
/// builds leaf records, links neighbours across LOD levels, stitches corner
/// heights in 3D mode, resolves leaf textures, emits texture seams, and
/// populates the stage's per-frame shader constants and ring buffers.
/// Returns non-zero if the stage is active.
GUEST_REPLACE(tera_ground_select) u8 GroundSelect(GroundStage* stage, Scene* scene, ViewContext* ctx, u32 stageIndex, u32 frameParity);

/// Sorts a seam list descending by (record pointer, neighbour pointer).
void SeamListSort(s32 count, Seam** items);

}  // namespace tera
