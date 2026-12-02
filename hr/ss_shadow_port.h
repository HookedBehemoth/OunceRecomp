// The screen-space shadow's two blocks from libs: gsys::ScreenSpaceShadow::UpdateView (the game's 0x8034eff0) and
// GetSizeBlock.
#pragma once

#include <cstdint>
#include <vector>

#include "scene_inputs.h"

namespace hr {

struct SsShadowBlocks {
    std::vector<uint8_t> context, size;
};

/// view: 3x4, projection: 4x4 (row major)
SsShadowBlocks ss_shadow_blocks(const SceneInputs::SsShadow& settings, const float (&view)[12], const float (&projection)[16],
                                float near_z, float far_z, uint32_t width, uint32_t height);

}  // namespace hr
