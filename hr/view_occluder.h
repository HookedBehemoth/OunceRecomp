// The main cull view's occluder O = [V+0x818] read back from its handed-over block (SceneInputs::engine_occluder), for
// the shape items' run lists (hr/submesh_runs.h).
#pragma once

#include <cstdint>
#include <vector>

#include "port/ccs_submesh_runs.h"

namespace hr {

/// The occluder O read back from its handed-over block (O's first 0x6e0 bytes, then its depth cells, pyramid cells and
/// levels: SceneInputs::engine_occluder), with the arrays it points at
struct ViewOccluder {
    port::CcsOccluder o;
    std::vector<port::OccluderDepthCell> cells;
    std::vector<port::OccluderPyramidCell> pyramid;
    std::vector<port::OccluderLevel> levels;
    /// false: the block is not a whole occluder
    bool read(const std::vector<uint8_t>& block);
};

}  // namespace hr
