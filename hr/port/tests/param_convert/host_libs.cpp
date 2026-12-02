// The libs/ variant of the material parameter converters: runs nn::g3d::ResShaderParam's Srt2d, Srt3d and TexSrt
// converters (libs/src/g3d/g3d_ResShaderParam.cpp, with nn::util::SinCosEst) on the cases emu.py wrote and compares
// the output words and the returned byte count with the engine's. The engine samples sin / cos from a 256-entry table
// (scaled by about 1.0000377, linearly interpolated); libs computes them, so the floats are a tolerance apart. Words the
// engine leaves unwritten must stay zero.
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
    // The sampled table's error: the scale (3.8e-5 relative) and the interpolation, against values up to ~100 * 4.
    libs_compare::tolerance = 2e-4f;
    libs_compare::absolute = 2e-3f;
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
        int r = ret == e_ret ? libs_compare::compare(got, want) : 2;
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
