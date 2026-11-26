// The sky SH of the ambient record (ambient.h).
#include "ambient.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hr {

void sky_light_block(const PaletteScene& p, const float sun_travel[3], float out[16]) {
    std::fill(out, out + 16, 0.0f);
    const double l = std::sqrt((double)sun_travel[0] * sun_travel[0] + (double)sun_travel[1] * sun_travel[1] + (double)sun_travel[2] * sun_travel[2]);
    for (int k = 0; k < 3; k++) out[k] = l > 0 ? (float)(-sun_travel[k] / l) : 0.0f;
    out[3] = 1;   // (P+0xaf0, STOPGAP(sky-light-w): 1 in every capture; its writer is untraced)
    out[4] = p.sky_adhoc;
    // (k = scene+0xdac x P+0x9cc: 2^-EV' x FogColor.a. The three attenuations only count with k > 0: AfParam_attenuationForGrd
    // (>= 0), AfParam_attenuationForSky (>= 0.5), the constant 0.3 (scene_env_wm_apply))
    const float k = std::exp2(-p.ev_adapted) * p.fog_color[3];
    out[8] = k > 0 ? std::max(p.af_grd, 0.0f) : 0.0f;
    out[9] = k > 0 ? std::max(p.af_sky, 0.5f) : 1.0f;
    out[10] = k > 0 ? 0.3f : 1.0f;
    out[11] = k;
    out[12] = p.fog_color[0], out[13] = p.fog_color[1], out[14] = p.fog_color[2], out[15] = 1;
}

}  // namespace hr
