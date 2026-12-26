// The spatial upscale that libs records where the game's own upscaler would run (libs/src/vk/vk_upscale.cpp)
#pragma once

#include "nn/gfx/gfx_CommandList.h"
#include "nn/types.h"

namespace vk {

enum class UpscaleFilter : u32 {
    Bilinear = 1,   // (upscale.comp's numbers)
    CatmullRom,
};

/// From the top left width x height of a texture to an image, both by their number in the texture pool
struct Upscale {
    UpscaleFilter filter = UpscaleFilter::Bilinear;
    u32 sourceId = 0, sourceWidth = 0, sourceHeight = 0;
    u32 outputId = 0, outputWidth = 0, outputHeight = 0;
};

/// Outside a rendering, ordered as the list's dispatches are
void RecordUpscale(nn::gfx::NativeCommandList* pList, const Upscale& upscale);

}  // namespace vk
