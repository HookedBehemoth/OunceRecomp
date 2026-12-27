#pragma once

#include "nn/types.h"

namespace ounce {

/// The 3D's scale against the output (render_scale): the game's own ratios up to 1, and those above it, which the host's upscaler takes
/// down. The pool of render targets has the size of the boot's choice, so one above both that and 1 waits for the next start
f32 GetChosenRenderScale();
f32 GetBootRenderScale();

/// The scale that takes the place of the game's dynamic resolution, which follows the GPU's time: each new scale made a new set of
/// render targets. 0: not yet. The game's own path fills fields that the 3D reads, so it runs for the first frames
f32 GetFixedRenderScale();
void CountDynamicResolution();
/// Each present: the settings' scale, and an upscaler that can take it
void UpdateRenderScale();

}  // namespace ounce
