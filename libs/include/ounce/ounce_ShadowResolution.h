#pragma once

#include "nn/types.h"

namespace ounce {

/// The scale of the sun's shadow maps (shadow_resolution) and of the local lights' (local_shadow_resolution). The pool of render
/// targets has the size of the boot's choices, so a larger one waits for the next start: the game stops when that pool is full
f32 GetSunShadowScale();
f32 GetLocalShadowScale();
/// What the boot's choices need of the pool beyond the game's own shadows
u64 GetShadowPoolGrowth();

}  // namespace ounce
