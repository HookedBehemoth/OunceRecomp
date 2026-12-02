// The libs/ variant of the texture SRT converter: runs nn::g3d::ResShaderParam's TexSrt converter (libs/src/g3d/
// g3d_ResShaderParam.cpp, with nn::util::SinCosEst; the mode picks ConvertTexSrtMaya / Max / SoftimageCallback) on the
// cases emu.py wrote and compares the 2x3 texture matrix (and the two words after it, which stay unwritten) and the
// returned byte count with the engine's ubo_param_convert_texsrt 0x814ebe60. The engine samples sin / cos from a
// 256-entry table (scaled by about 1.0000377, linearly interpolated); libs computes them, so the floats are a tolerance
// apart: relative to the terms that cancel (scale times translation, up to ~100 x 100).
// Build and run: LIBS=1 hr/port/tests/texsrt [seed]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/g3d/g3d_ResShaderParam.h"
#include "port/tests/libs_compare.h"

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    uint32_t n = 0, bad = 0, inexact = 0, perMode[3] = {}, badMode[3] = {};
    float worst = 0.0f;   // the largest difference over the word's scale
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint8_t src[0x18], e_out[0x20];
        uint32_t e_ret;
        rd(src, sizeof src); rd(e_out, sizeof e_out); rd(&e_ret, 4);
        nn::g3d::TexSrt srt;
        std::memcpy(&srt, src, sizeof srt);
        nn::g3d::ResShaderParam param;
        param.SetType(nn::g3d::ResShaderParam::Type_TexSrt);
        param.InstallDefaultConverter();
        alignas(16) uint8_t out[0x20] = {};
        const uint32_t ret = param.Convert(out, src);
        std::vector<uint32_t> got(8), want(8);
        std::memcpy(got.data(), out, sizeof out);
        std::memcpy(want.data(), e_out, sizeof e_out);
        // The tolerance of each word: the rounding of the sine and cosine (the same table as the engine's; its slopes are
        // computed here) times the scale the word multiplies it by: |scale| for the rotation words, |scale| (1 +
        // |translation|) for the translation words, whose terms cancel.
        const float s = std::fmax(std::fabs(srt.scale.x), std::fabs(srt.scale.y));
        const float t = 1.0f + std::fabs(srt.translation.x) + std::fabs(srt.translation.y);
        int r = ret == e_ret ? 0 : 2;
        for (int i = 0; i < 8 && r < 2; i++) {
            if (got[i] == want[i]) continue;
            libs_compare::tolerance = 1e-6f;
            libs_compare::absolute = std::fmax(1e-7f, 1e-6f * s * (i >= 4 ? t : 1.0f));
            r = libs_compare::near(got[i], want[i]) ? 1 : 2;
            float g, w;
            std::memcpy(&g, &got[i], 4);
            std::memcpy(&w, &want[i], 4);
            const float ratio = std::fabs(g - w) / std::fmax(1e-30f, s * (i >= 4 ? t : 1.0f));
            if (ratio > worst) worst = ratio;
        }
        const uint32_t mode = srt.mode < 3 ? srt.mode : 0;
        perMode[mode]++;
        if (r == 1) inexact++;
        if (r == 2) {
            badMode[mode]++;
            if (bad++ < 10) {
                std::printf("case %u differs (mode %u, ret %u / %u):", ci, srt.mode, ret, e_ret);
                for (int i = 0; i < 8; i++) {
                    float g, w;
                    std::memcpy(&g, &got[i], 4);
                    std::memcpy(&w, &want[i], 4);
                    std::printf(" %g/%g", g, w);
                }
                std::printf("\n");
            }
        }
    }
    std::printf("per mode (cases / beyond): maya %u / %u, max %u / %u, softimage %u / %u\n", perMode[0], badMode[0],
                perMode[1], badMode[1], perMode[2], badMode[2]);
    std::printf("largest difference over the word's scale: %g\n", worst);
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
