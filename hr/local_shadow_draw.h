// What hr draws the local shadows with: each light's camera and box (gsys::LocalShadowLight::UpdateCamera), the resolve's
// block and program variation (gsys::FillLocalShadowBlock), from the lights as the game holds them
// (SceneInputs::LocalShadowInputs). The casters are hr's lists (SceneInputs::LocalShadowLists).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "scene_inputs.h"

namespace hr {

/// view / projection: the main camera's; width / height: the mask's. A light that draws nothing is left out; log names the rest
std::vector<SceneInputs::LocalShadowDraw> local_shadow_draws(const SceneInputs::LocalShadowInputs& in, const SceneInputs::LocalShadowLists& lists,
                                                             const float (&view)[12], const float (&projection)[16], uint32_t width,
                                                             uint32_t height, std::string& log);

}  // namespace hr
