// A shape's submesh runs as render_job_record 0x80084de0 draws them (docs/graphics/shadows.md "Recipe: per-submesh
// selection"): the path choice of hr/port/rjr_draw_path.h for a shape item whose LOD mesh has several submeshes, and the
// run loop hr/port/rjr_run_loop.h over the boxes hr/port/submesh_boxes_world_update.h writes.
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

#include "port/cull_frustum_aabb.h"

namespace hr {

struct Shape;

/// A pass's inputs to the path choice, handed over per hr pass (SceneInputs::pass_cull): the draw flags w21
/// (hr/port/rjr_job_mask.h: 0, 0x80, 0xc1, 0xc3, | 8) and the cull volume V of the job's camera record
/// ([P+0x18] + 0x480·b[ctx+0x63] + 0x2f0)
struct PassCull {
    uint32_t w21 = 0;
    port::CullVolume volume;
};

/// The index ranges (first index, index count) the game draws for the shape at LOD lod in a pass with the inputs pc,
/// world the shape's bone matrix as the model's matrix buffer holds it (3x4 rows). False: the shape is drawn whole (the
/// path f & 0x51 == 0, a skinned shape, a meshlet shape, or no submesh table); true with runs empty: no run is visible
/// path_flags: the shape item's w[SI+0x54] as the engine had it (Instance::path_flags), kPathFlagsUnknown when not handed
/// over. false: the whole LOD mesh is drawn (runs empty); true: the runs (none: nothing drawn)
constexpr uint32_t kPathFlagsUnknown = ~0u;
bool submesh_runs(const Shape& shape, int lod, const float world[12], const float offset[3], uint32_t path_flags, const PassCull& pc,
                  std::vector<std::pair<uint32_t, uint32_t>>& runs);

}  // namespace hr
