// The terrain drawn from the engine's selection: the Ground stage as the mirror hands it over after
// tera_view_mask_build 0x8043d720 (SceneInputs::TerrainSelection), rebuilt as the stage the ports read and drawn through
// hr/port/terrain/ground_draw's loops (tera_shape_parse, tera_shape_gate, tera_ground_draws). The port writes the record and
// seam blocks (gsys_user1) into hr's buffers. TerrainStage keeps one frame's stage: blocks and texture entries are made
// the first time a record or seam is drawn and shared by every later shape, as in the engine.
#pragma once

#include <cstdint>
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "scene_inputs.h"

namespace hr {

/// One patch draw of a shape, in the engine's order
struct TerrainPatch {
    bool seam = false;
    uint8_t mesh = 0;               // (the meshes table index 0..5: 0 / 1 records, 2 / 3 z seams, 4 / 5 x seams)
    int32_t base_instance = 0;      // (log2(resolution) - half)
    int32_t record = -1;            // (the record's position in TerrainSelection::records)
    int32_t neighbour = -1;         // (seams: the neighbour's position)
    uint32_t block_offset = 0;      // (the block's offset in TerrainStage::record_blocks / seam_blocks)
    uint32_t block_size = 0;
};

struct TerrainShapeDraws {
    bool drawn = false;             // (false: the shape is not terrain, or gated off for this pass)
    bool blend = false;             // (the LOD0 blend state around the draws)
    int32_t vertex_total = 0;
    std::vector<TerrainPatch> patches;
};

class TerrainStage {
public:
    TerrainStage();
    ~TerrainStage();
    /// Builds the stage from the hand-over (its pointers resolved against its own tables). False: an unresolved pointer
    /// (error says which)
    bool build(const SceneInputs::TerrainSelection& sel, std::string& error);
    /// The draws of the shape with material name `material` (draw_deformable_model's per-shape part)
    TerrainShapeDraws draws(const char* material);
    /// The block bytes the port wrote (index · aligned size: TerrainPatch::block_offset)
    const std::vector<uint8_t>& record_blocks() const;
    const std::vector<uint8_t>& seam_blocks() const;
    /// After draws(): the levels (node bits & 0x0f) of record `record`'s texture entry (its +0x78, ground_draw's): [0]
    /// the main placement's node, [1 + j] extras[j]'s (draw_deformable_model's rebinds k = 0, 2, 3, 6, 7, 8); -1 for a
    /// null node or no entry
    std::array<int, 6> entry_levels(int record) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_;
};

}  // namespace hr
