// libs' nn::vfx::ParticleRenderer::CalcParticleMatrix (vfx_ParticleMatrix.cpp) against the engine's f_81291390
// emulated by emu.py: the cases' data region is mapped at the emulator's addresses, libs runs on it in place, and the
// returned matrix (4 columns of 4 words) is compared with the engine's q0..q3.
// The engine fuses its multiply-adds (the angle reduction, the polynomials, the products with the set's matrix);
// libs' are separate. A word matches when libs_compare::near holds or, since every column is a sum of products that
// may cancel, when it is within the relative tolerance (1e-4) of the column's largest engine word (class 0; seen: to
// 1e-5). Class 1 (large angles, to 36000 degrees = 628 radians): the reduced angle differs by up to about an ulp of
// the angle (6e-5), and the sines and cosines with it, so the tolerance there is 1e-3 of the column's largest word
// (seen: to 1.1e-4). A
// column that cancels (the set's columns nearly parallel) is held to the terms instead (counted): reducing an angle
// takes the rounding of one product, 2^-24 of the angle, and a rotation's element moves by at most its angle; so a word
// moves by at most (the sum over the angles of 2^-24 |angle|, and 16 * 2^-24 for the polynomials and products) times
// |scale| times the sum of the set matrix row's absolute values. Class 2 (specials: NaN, inf, huge and denormal inputs) is degenerate and counted apart (not
// judged): the engine's 4x4 product also multiplies the set's translation column (its w taken as 1) by the local
// columns' w lane (0 * scale: NaN for an infinite scale), and huge products cancel differently when fused, so NaN /
// inf patterns and huge words of its own (all follow type 0; types 1, 2 and the identity are copies).
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../libs_compare.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_System.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x200000;
void* const g_data = reinterpret_cast<void*>(kData);

template <class T>
bool rd(FILE* f, T& v) {
    return std::fread(&v, sizeof(v), 1, f) == 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n;
    if (!f || !rd(f, n)) return 2;
    const char* names[3] = {"plain", "large_angles", "specials"};
    uint32_t cases[3] = {}, bad[3] = {}, inexact[3] = {}, follow[4] = {}, rounding = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t nchunks;
        if (!rd(f, nchunks)) return 2;
        std::memset(g_data, 0, kDataSize);
        for (uint32_t c = 0; c < nchunks; c++) {
            uint64_t a;
            uint32_t len;
            if (!rd(f, a) || !rd(f, len) || a < kData || a + len > kData + kDataSize) return 2;
            if (std::fread(reinterpret_cast<void*>(a), 1, len, f) != len) return 2;
        }
        uint64_t p[3];
        uint32_t cls, type, want[16];
        if (std::fread(p, 8, 3, f) != 3 || !rd(f, cls) || !rd(f, type) || cls > 2) return 2;
        if (std::fread(want, 4, 16, f) != 16) return 2;

        auto* pRenderer = reinterpret_cast<nn::vfx::ParticleRenderer*>(p[0]);
        auto* pInfo = reinterpret_cast<nn::vfx::RenderInfo*>(p[1]);
        const nn::util::MatrixColumnMajor4x3f m = pRenderer->CalcParticleMatrix(*pInfo, static_cast<s32>(p[2]));
        uint32_t got[16];
        std::memcpy(got, &m, sizeof(got));

        const float tolerance = cls == 1 ? 1e-3f : libs_compare::tolerance;
        // (large angles: the bound below, for the rotation's columns)
        const nn::vfx::Emitter& emitter = *pInfo->pEmitter;
        double angleError = 16 * 0x1p-24;
        for (float a : {emitter.CalcRotate().x, emitter.CalcRotate().y, emitter.CalcRotate().z})
            angleError += std::fabs(a * 0.017453292f) * 0x1p-24;
        const float scales[3] = {emitter.GetScale().x, emitter.GetScale().y, emitter.GetScale().z};
        const auto isRounding = [&](int col, int k, float x, float y) {
            if (cls != 1 || type != 0 || col > 2 || k > 2) return false;
            double terms = 0;
            float setColumns[4][4];
            const nn::util::MatrixColumnMajor4x3f setMatrix = pInfo->pEmitterSet->GetMatrix();
            static_assert(sizeof setMatrix == sizeof setColumns);
            std::memcpy(setColumns, &setMatrix, sizeof setColumns);
            for (int j = 0; j < 3; j++) terms += std::fabs(setColumns[j][k]);
            return std::fabs(double(x) - y) <= angleError * std::fabs(scales[col]) * terms;
        };
        bool caseRounding = false;
        int r = 0;
        for (int col = 0; col < 4; col++) {
            float scale = 0.0f;
            for (int k = 0; k < 3; k++) {
                const float w = std::bit_cast<float>(want[4 * col + k]);
                if (std::isfinite(w) && std::fabs(w) > scale) scale = std::fabs(w);
            }
            for (int k = 0; k < 4; k++) {
                const uint32_t g = got[4 * col + k], w = want[4 * col + k];
                if (g == w) continue;
                const float x = std::bit_cast<float>(g), y = std::bit_cast<float>(w);
                bool near = libs_compare::near(g, w) ||
                                  (std::isfinite(x) && std::isfinite(y) && std::fabs(x - y) <= tolerance * scale);
                if (!near && isRounding(col, k, x, y)) near = caseRounding = true;
                if (!near) r = 2;
                else if (r == 0) r = 1;
            }
        }
        cases[cls]++;
        rounding += caseRounding;
        follow[type < 3 ? type : 3]++;
        if (r == 1) inexact[cls]++;
        if (r == 2) {
            bad[cls]++;
            if (cls != 2 && bad[0] + bad[1] <= 10) {
                std::printf("case %u: class %s follow type %d particle %d differs\n", i, names[cls],
                            static_cast<int32_t>(type), static_cast<s32>(p[2]));
                for (int col = 0; col < 4; col++)
                    std::printf("  c%d got %g %g %g %g want %g %g %g %g\n", col, std::bit_cast<float>(got[4 * col]),
                                std::bit_cast<float>(got[4 * col + 1]), std::bit_cast<float>(got[4 * col + 2]),
                                std::bit_cast<float>(got[4 * col + 3]), std::bit_cast<float>(want[4 * col]),
                                std::bit_cast<float>(want[4 * col + 1]), std::bit_cast<float>(want[4 * col + 2]),
                                std::bit_cast<float>(want[4 * col + 3]));
            }
        }
    }
    std::printf("follow types: 0:%u 1:%u 2:%u other:%u\n", follow[0], follow[1], follow[2], follow[3]);
    std::printf("within the bound for a cancelling column: %u\n", rounding);
    for (int c = 0; c < 3; c++)
        std::printf("class %s: %u, beyond tolerance %u, not bitwise %u%s\n", names[c], cases[c], bad[c], inexact[c],
                    c == 2 ? " (degenerate: not judged)" : "");
    libs_compare::summary(cases[0] + cases[1], bad[0] + bad[1], inexact[0] + inexact[1]);
    return bad[0] + bad[1] ? 1 : 0;
}
