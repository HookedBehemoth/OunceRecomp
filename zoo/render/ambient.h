// The ambient record's sky SH (docs/graphics/ambient-probe.md 1a): the game's `sky_analyze` compute (AglShader,
// 499dbfd0721d2858) on the CPU. It integrates the main view's sky LUT (LUT set 1, 256x256 RGBA16F, sky.md) over a
// 1024-point Fibonacci sphere into L0 / L1 SH, which the game adds into gsys_user1 +0x30..+0x6c and the Model FS reads
// (weighted by env 0x224 and the bake's per-texel SH).
#pragma once

#include <vector>

#include "palette.h"

namespace hr {

/// sky_analyze's c3: the exposure object's light block (+0x150, 16 floats; ambient-probe.md 1a), written by
/// exposure_light_readback from the env-param object: +0x00 the direction to the main light (-travel, normalised),
/// +0x0c 1, +0x10 SkyLightAdhocScale (I), +0x20..+0x28 the fog's attenuations when the fog weight k > 0 (else 0, 1, 1),
/// +0x2c k = 2^-EV' x FogColor.a, +0x30 FogColor.rgb, +0x3c 1
void sky_light_block(const PaletteScene& p, const float sun_travel[3], float out[16]);

/// The sky SH from a sky LUT (w x h RGBA floats, row 0 at v = 0, bilinear, clamp to edge) and the light block:
/// sh[0] = +0x30 (L0), sh[1] = +0x40 (L1 y, up), sh[2] = +0x50 (L1 z), sh[3] = +0x60 (L1 x), rgb each
void sky_analyze(const std::vector<float>& lut, int w, int h, const float c[16], float sh[4][3]);

}  // namespace hr
