#pragma once

#include "nn/types.h"

namespace nn::vfx {

/// The curl noise the system's 3D texture is filled with: 32x32x32 texels of R, G, B (8 bits each), by z, y, x
/// (vfx_CurlNoiseData.cpp, generated from the game image)
constexpr s32 CurlNoiseSize = 32;
constexpr u64 CurlNoiseRgb8Size = 3ull * CurlNoiseSize * CurlNoiseSize * CurlNoiseSize;
extern const u8 CurlNoiseRgb8[CurlNoiseRgb8Size];

}  // namespace nn::vfx
