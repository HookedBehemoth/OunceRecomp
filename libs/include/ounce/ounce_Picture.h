#pragma once

#include "nn/types.h"

namespace ounce {

/// The picture's size as the boot chose it, the width and the height above it: the largest frame when the frame follows
/// the window, the screen's shape at the output's height with Ultrawide, else the Output resolution
u64 BootPictureSize();

}  // namespace ounce
