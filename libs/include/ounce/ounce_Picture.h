#pragma once

#include "nn/types.h"

namespace ounce {

/// The picture's size as the boot chose it, the width and the height above it: the largest frame when the frame follows
/// the window, the screen's shape at the output's height with Ultrawide, else the Output resolution
u64 BootPictureSize();

/// The Output resolution (output_res): what the game takes for the display's size. Its frame is that times its graphics scale
/// (nn::oe::GetCurrentGraphicsScale)
struct OutputSize {
    u32 width, height;
};
OutputSize GetOutputSize();
/// Whether it is another than the game's own, 2048 x 1152: four fifths of 2560 x 1440. In the hand it never is
bool HasOwnOutputSize();

/// The memory of the game's pool of render targets, for one that has `shipped` bytes for 2560 x 1440 (rt_pool_mb, else as below).
/// It grows with the pixels of the output, or of the wide picture (its width and the height above it; 0: none), up to those of 3840 x
/// 2160: a larger picture is only the room that the frame is drawn in. And it has 512 MB at least: the shipped 305 MB ran out in Castle
/// Town's guard house
u64 GetRenderTargetPoolSize(u64 shipped, OutputSize output, u64 widePicture, u64 askedMb);

}  // namespace ounce
