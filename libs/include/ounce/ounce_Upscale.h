#pragma once

#include "nn/types.h"

struct NvnCommandBufferObject;

namespace ounce {

/// What takes the 3D from its render size to the output, in the setting's order; it may change while the game runs. The game's own network only
/// enlarges. The others are ours, recorded in its place, and take a larger 3D down too. At a scale of 1 none runs: the anti-aliasing writes the output
enum class Upscaler : int { Game, Bilinear, CatmullRom };

Upscaler GetUpscaler();
void SetUpscaler(Upscaler upscaler);
const char* GetUpscalerName(Upscaler upscaler);
constexpr bool CanUpscale(Upscaler upscaler, f32 scale) { return upscaler != Upscaler::Game || scale <= 1.0f; }

/// What the game gives its network: the anti-aliased color, the image to fill, and the ratio's own parameter
struct Upscale {
    u32 colorId, width, height;
    u32 outputId, outputWidth, outputHeight;
    f32 sharpness;
};
/// One of ours
void RecordUpscale(NvnCommandBufferObject* pCommands, const Upscale& upscale);

}  // namespace ounce
