#pragma once

#include "nn/types.h"

namespace ounce {

/// The game's pool of render targets has 305 MB, for a 3D of 1920 x 1080 at most: a larger output, a 3D scale above 1 and larger shadows
/// need more. Full, it stops the game. It lies in memory of its own (agl::DynamicTextureRecord::Create)
inline constexpr u64 kShippedRenderTargetPool = 0x13100000;
/// The size that the game asks for, before it makes the pool: larger by what the boot's settings need
void GrowRenderTargetPool(u64* pSize);

}  // namespace ounce
