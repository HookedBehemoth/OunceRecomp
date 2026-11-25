// The ambient record's sky SH (docs/graphics/ambient-probe.md 1a): the light block of the game's `sky_analyze` compute
// (AglShader, 499dbfd0721d2858), which the renderer runs on the GPU over the sky's LUT (pass_sky_lut) and which adds L0 / L1 SH into
// gsys_user1 +0x30..+0x6c for the Model FS (weighted by env 0x224 and the bake's per-texel SH).
#pragma once

#include <vector>

#include "palette.h"

namespace hr {

/// sky_analyze's c3: the exposure object's light block (+0x150, 16 floats; ambient-probe.md 1a), written by
/// exposure_light_readback from the env-param object: +0x00 the direction to the main light (-travel, normalised),
/// +0x0c 1, +0x10 SkyLightAdhocScale (I), +0x20..+0x28 the fog's attenuations when the fog weight k > 0 (else 0, 1, 1),
/// +0x2c k = 2^-EV' x FogColor.a, +0x30 FogColor.rgb, +0x3c 1
void sky_light_block(const PaletteScene& p, const float sun_travel[3], float out[16]);

}  // namespace hr
