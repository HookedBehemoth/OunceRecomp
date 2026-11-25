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
    out[3] = 1;   // (P+0xaf0: 1 in every capture)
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

void sky_analyze(const std::vector<float>& lut, int w, int h, const float c[16], float sh[4][3]) {
    double acc[4][3] = {};
    const auto texel = [&](int x, int y, int ch) { return (double)lut[4 * ((size_t)y * w + x) + ch]; };
    constexpr int N = 1024;   // (one 32x32 group, invocation i = 32 y + x)
    for (int i = 0; i < N; i++) {
        const double z = 1 - (2.0 * i + 1) / N, r = std::sqrt(std::max(1 - z * z, 0.0));
        double ip;
        const double ph = 2 * M_PI * std::modf(i * 0.618034, &ip);
        const double x = r * std::cos(ph), y = r * std::sin(ph);   // (a Fibonacci sphere; y is up)
        const double t = std::clamp((x * c[0] + y * c[1] + z * c[2]) * 0.5 + 0.5, 0.0, 1.0);
        const double u = 1 - std::acos(t) * 2 / M_PI, v = y * c[3] * 0.5 + 0.5;
        // (bilinear, clamp to edge)
        const double fx = std::clamp(u * w - 0.5, 0.0, (double)(w - 1)), fy = std::clamp(v * h - 0.5, 0.0, (double)(h - 1));
        const int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy), x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
        const double ax = fx - x0, ay = fy - y0;
        double s[4];
        for (int ch = 0; ch < 4; ch++)
            s[ch] = (texel(x0, y0, ch) * (1 - ax) + texel(x1, y0, ch) * ax) * (1 - ay) + (texel(x0, y1, ch) * (1 - ax) + texel(x1, y1, ch) * ax) * ay;
        // (the sky's colour x alpha x the adhoc scale, then the fog blend toward FogColor)
        double col[3];
        for (int ch = 0; ch < 3; ch++) col[ch] = s[ch] * s[3] * c[4];
        const double f = std::sqrt(std::clamp(c[11] * 4.0, 0.0, 1.0)) * (std::pow(std::clamp(y * c[3], 0.0, 1.0), (double)c[9]) * (c[10] - c[11]) + c[11]);
        for (int ch = 0; ch < 3; ch++) col[ch] += f * (c[12 + ch] - col[ch]);
        const double basis[4] = {0.282095, 0.488603 * y, 0.488603 * z, 0.488603 * x};
        for (int b = 0; b < 4; b++)
            for (int ch = 0; ch < 3; ch++) acc[b][ch] += basis[b] * col[ch];
    }
    const double k = 4 * M_PI / N;
    for (int b = 0; b < 4; b++)
        for (int ch = 0; ch < 3; ch++) sh[b][ch] = (float)(acc[b][ch] * k);
}

}  // namespace hr
