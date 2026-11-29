// A shape's submesh runs as render_job_record 0x80084de0 draws them (docs/graphics/shadows.md "Recipe: per-submesh
// selection"): the path choice of hr/port/render/job_record.h (draw_path_choose) for a shape item whose LOD mesh has several
// submeshes, and its run loop draw_visible_runs over the boxes render::submesh_boxes_world_update writes.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "gsys/gsys_Occluder.h"
#include "sead/sead_Frustum.h"

namespace hr {

struct Shape;

/// A pass's inputs to the path choice, handed over per hr pass (SceneInputs::pass_cull): the draw flags w21
/// (hr/port/render/job_record.h job_mask_compute: 0, 0x80, 0xc1, 0xc3, | 8) and the cull volume V of the job's camera record
/// ([P+0x18] + 0x480·b[ctx+0x63] + 0x2f0)
///
/// For a cascade layer (camera slots 5, 6, 7 = layers 0, 1, 2), also what the cascade test of cull_cpu_shapes
/// 0x800a0464..0x800a06a0 reads: the main cull view V's camera F = [V+0x18 + 8k]'s view matrix by columns (F+0x108) and its
/// near / far (F+0x1c8 / F+0x1cc) (camera_given), and the cascade's skip word (skip_given; engine-computed)
struct PassCull {
    uint32_t w21 = 0;
    sead::CameraVolume volume;
    bool camera_given = false;
    float view_columns[16] = {};
    float near_distance = 0, far_distance = 0;
    bool skip_given = false;
    float cascade_skip = 0;
    /// The job's context setup inputs (render/job_context.h job_context_setup), handed over at the compared present
    /// (model_mirror.c mirror_rjr_p): K 0xb0, P 0x5d0, the view P.views + 0x480 i 0x480, P+0x450's entry 0x18 and its
    /// item 8, then i and the job's draw flags w21 (a word each); empty: not handed over
    static constexpr size_t kJobInputsSize = 0xb0 + 0x5d0 + 0x480 + 0x18 + 8 + 8;
    std::vector<uint8_t> job_inputs;
};

/// The index ranges (first index, index count) the game draws for the shape at LOD lod in a pass with the inputs pc,
/// world the shape's bone matrix as the model's matrix buffer holds it (3x4 rows). False: the shape is drawn whole (the
/// path f & 0x51 == 0, a skinned shape, a meshlet shape, or no submesh table); true with runs empty: no run is visible
/// path_flags: the shape item's w[SI+0x54] as the engine had it (Instance::path_flags), kPathFlagsUnknown when not handed
/// over. false: the whole LOD mesh is drawn (runs empty); true: the runs (none: nothing drawn)
/// occluder: the main cull view's occluder O = [V+0x818] (SceneInputs::engine_occluder, ViewOccluder), the one
/// cull_cpu_shapes builds the item's per-view run list with; nullptr: none handed over
constexpr uint32_t kPathFlagsUnknown = ~0u;
/// given_list: the item's view list as cull_cpu_shapes built it on the port (cull_port_runs: {first, count, lod} runs),
/// drawn in place of the list built here from hr's boxes; nullptr: built here
bool submesh_runs(const Shape& shape, int lod, const float world[12], const float offset[3], uint32_t path_flags, const PassCull& pc,
                  const gsys::GridOccluder* occluder, std::vector<std::pair<uint32_t, uint32_t>>& runs,
                  const std::vector<std::array<uint16_t, 3>>* given_list = nullptr);


/// The shape's submesh boxes in world space as submesh_boxes_world_update 0x800acd20 writes [entry+0x40] (every LOD's,
/// LOD after LOD; 8 floats each: min x y z w, max x y z w), from the same matrix buffer and offset as submesh_runs;
/// false: the shape has no box table
bool submesh_world_boxes(const Shape& shape, const float world[12], const float offset[3], std::vector<float>& out);

struct ViewOccluder;
/// Parse the engine occluder hand-over block into a shared ViewOccluder; null when the block is not a whole occluder
std::shared_ptr<ViewOccluder> parse_view_occluder(const std::vector<uint8_t>& block);

}  // namespace hr
