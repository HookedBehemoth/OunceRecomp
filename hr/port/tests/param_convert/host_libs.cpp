// The libs/ variant of the material parameter converters: runs nn::g3d::ResShaderParam's Srt2d, Srt3d and TexSrt
// converters (libs/src/g3d/g3d_ResShaderParam.cpp) on the cases emu.py wrote and compares the output words and the
// returned byte count with the engine's. The 2D ones use the engine's table (nn::util::SinCosSample): a narrow tolerance.
// The 3D one computes its sines with nn::util::SinCosEst, which is not the engine's: a wide one. Words the engine leaves
// unwritten must stay zero.
// Build and run: LIBS=1 hr/port/tests/run.sh param_convert [seed]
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
    uint32_t n = 0, bad = 0, inexact = 0;
    rd(&n, 4);
    static const nn::g3d::ResShaderParam::Type kTypes[3] = {nn::g3d::ResShaderParam::Type_Srt2d,
                                                            nn::g3d::ResShaderParam::Type_Srt3d,
                                                            nn::g3d::ResShaderParam::Type_TexSrt};
    for (uint32_t ci = 0; ci < n; ci++) {
        uint32_t kind, e_ret;
        uint8_t src[0x24], e_out[0x30];
        rd(&kind, 4); rd(src, sizeof src); rd(e_out, sizeof e_out); rd(&e_ret, 4);
        nn::g3d::ResShaderParam param;
        param.SetType(kTypes[kind]);
        param.InstallDefaultConverter();
        alignas(16) uint8_t out[0x30] = {};
        const uint32_t ret = param.Convert(out, src);
        std::vector<uint32_t> got(12), want(12);
        std::memcpy(got.data(), out, sizeof out);
        std::memcpy(want.data(), e_out, sizeof e_out);
        libs_compare::tolerance = kind == 1 ? 2e-4f : 2e-6f;
        // The texture matrix's translation words are sums of products that may cancel: an error relative to the products
        // (the source: mode, scale.xy, rotate, translation.xy)
        float v[6];
        std::memcpy(v, src, sizeof v);
        const float product = std::fmax(std::fabs(v[1]), std::fabs(v[2])) * (1.0f + std::fabs(v[4]) + std::fabs(v[5]));
        libs_compare::absolute = kind == 1 ? 2e-3f : kind == 0 ? 1e-5f : std::fmax(1e-5f, 1e-6f * product);
        int r = ret == e_ret ? libs_compare::compare_floats(got, want) : 2;
        if (r == 1) inexact++;
        if (r == 2 && bad++ < 10) {
            std::printf("case %u differs (kind %u, ret %u / %u):", ci, kind, ret, e_ret);
            for (int i = 0; i < 12; i++) {
                float g, w;
                std::memcpy(&g, &got[i], 4);
                std::memcpy(&w, &want[i], 4);
                std::printf(" %g/%g", g, w);
            }
            std::printf("\n");
        }
    }
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
