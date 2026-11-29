// The main cull view's occluder O = [V+0x818] parsed once from its handed-over block into the layout-exact
// gsys::GridOccluder and passed typed through SceneInputs::engine_occluder().
#pragma once

#include <cstdint>
#include <vector>

#include "gsys/gsys_Occluder.h"

namespace hr {

/// The occluder O (layout-exact gsys::GridOccluder) read from its handed-over block (first 0x6e0 bytes, then its
/// contiguous GridCell, GridPyramidCell, and GridPyramidLevel arrays) with pointers fixed up to its vectors.
struct ViewOccluder {
    gsys::GridOccluder occ{};
    std::vector<gsys::GridCell> cells;
    std::vector<gsys::GridPyramidCell> pyramid;
    std::vector<gsys::GridPyramidLevel> levels;

    /// false: the block is not a whole occluder
    bool read(const std::vector<uint8_t>& block);
};

}  // namespace hr
