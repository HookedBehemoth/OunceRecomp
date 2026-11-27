// The main cull view's occluder O = [V+0x818] read back from its handed-over block (SceneInputs::engine_occluder), for
// the shape items' run lists (hr/submesh_runs.h).
#pragma once

#include <cstdint>
#include <vector>

#include "port/render/submesh_types.h"

namespace hr {

/// The occluder O read back from its handed-over block (O's first 0x6e0 bytes, then its depth cells, pyramid cells and
/// levels: SceneInputs::engine_occluder), with the arrays it points at
struct ViewOccluder {
    port::render::SubmeshOccluder o;
    std::vector<port::cull::OccluderDepthCell> cells;
    std::vector<port::cull::OccluderPyramidCell> pyramid;
    std::vector<port::cull::OccluderLevel> levels;
    /// false: the block is not a whole occluder
    bool read(const std::vector<uint8_t>& block);
};

}  // namespace hr
