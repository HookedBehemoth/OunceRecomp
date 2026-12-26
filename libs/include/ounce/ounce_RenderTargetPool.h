#pragma once

#include "nn/types.h"

namespace ounce {

/// The game's pool of render targets has 305 MB, for a 3D of 1920 x 1080 at most: a larger output, a 3D scale above 1 and larger shadows
/// need more. Full, it stops the game. The heap that it lies in, and the memory the game has at all, grow by as much
inline constexpr u64 kShippedRenderTargetPool = 0x13100000;
/// By the boot's settings
u64 GetRenderTargetPoolGrowth();
/// The size that the game asks for, before it makes the pool
void GrowRenderTargetPool(u64* pSize);

}  // namespace ounce
