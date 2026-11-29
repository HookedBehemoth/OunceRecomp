#pragma once

#include "nn/types.h"
#include "tera/tera_Node.h"

namespace tera {

/// Regular spatial grid covering all leaf patches at a single quadtree level,
/// used to resolve same-level and coarser-level neighbour links after selection.
struct NeighbourLevel {
    Record* cells[0x640];
    sead::BoundBox2f bounds;
    f32 cell_size;
    u32 level;
    s32 width;
    s32 height;
};
static_assert(sizeof(NeighbourLevel) == 0x3220);
static_assert(NN_OFFSETOF(NeighbourLevel, bounds) == 0x3200);
static_assert(NN_OFFSETOF(NeighbourLevel, width) == 0x3218);

/// Per-level neighbour lookup grid (16 quadtree levels).
struct NeighbourGrid {
    sead::Buffer<NeighbourLevel> levels;
};
static_assert(sizeof(NeighbourGrid) == 0x10);

/// Selects visible ground patches for one view: walks the terrain quadtree,
/// builds leaf records, links neighbours across LOD levels, stitches corner
/// heights in 3D mode, resolves leaf textures, emits texture seams, and
/// populates the stage's per-frame shader constants and ring buffers.
/// Returns non-zero if the stage is active.
u8 GroundSelect(GroundStage* stage, Scene* scene, ViewContext* ctx, u32 stageIndex, u32 frameParity);

/// Sorts a seam list descending by (record pointer, neighbour pointer).
void SeamListSort(s32 count, Seam** items);

}  // namespace tera
