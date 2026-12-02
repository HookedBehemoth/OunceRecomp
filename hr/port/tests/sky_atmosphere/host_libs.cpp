// Compares gsys::UpdateSkyAtmosphere (libs/src/gsys/gsys_SkyAtmosphere.cpp) with the engine's functions from emu.py.
// Set apart: a view matrix without an inverse (the engine's camera height is a left-over register).
// Rounding: five words are differences of nearly equal squares or radii (the engine's fused multiply-adds round them once,
// libs' plain operations twice). Their squares are compared within 2^-21 of the radii's squares, the differences of radii
// within 1.25 x 2^-23 of the radii (closer than the 0.001 the radius is kept off the ground). A camera above the atmosphere
// (a height h over 1) multiplies the rounding of top^2 - ground^2, 2^-24 (top^2 + ground^2) on each side, by h^2: the bounds
// grow by that (h^2 - 1 times).
// Build and run: LIBS=1 hr/port/tests/run.sh sky_atmosphere [seed]
#include "port/tests/arena.h"

#include "gsys/gsys_SkyAtmosphere.h"

using namespace arena;

namespace {

/// Whether a word not near the engine's is one of the five, within its bound
bool rounded(const Case& k, uint32_t off) {
    const auto& sky = at<gsys::RmSkyGround>(k.a[0]);
    const float ground = sky.planetRadius, top = sky.atmosphereRadius, eps = 0x1p-21f;
    const float want = bf(g_want_word), got = at<float>(kData + off);
    for (int i = 0; i < 3; i++) {
        const auto& view = sky.pFogSettings[i];
        auto& atmosphere = sky.pFogSettings[i].GetAtmosphereBlock();
        if (kData + off == u(&view.unkB74)) return want <= 0 && got <= 0 && std::fabs(want * want - got * got) < eps;
        const uint64_t base = u(atmosphere.GetCpuAddress()) + atmosphere.GetLayout()->pMembers[0].offset;
        if (!in(base) || kData + off < base || kData + off >= base + 0xf0) continue;
        const auto& block = at<gsys::SkyAtmosphereBlock>(base);
        const float* word = &at<float>(kData + off);
        const float largest = std::fmax(top, block.toGround + ground), extra = std::fmax(block.height * block.height - 1.0f, 0.0f) * 0x1p-23f * (top * top + ground * ground),
                    bound = eps * largest * largest + extra;
        if (word == &block.toHorizon && std::isnan(want)) return std::fabs(block.toGround) <= eps * largest;
        if (word == &block.toHorizon) return std::fabs(want * want - got * got) <= bound;
        if (word == &block.toGround || word == &block.toTop) return std::fabs(want - got) <= 0x1.4p-23f * largest + extra / (2 * (block.toGround + ground));
        if (word != &block.toHorizonMax) continue;
        // (a camera on the ground: the engine's difference can round to below 0, its root is then not a number)
        if (std::isnan(want)) return std::fabs(block.toGround) <= eps * largest;
        // (the longest path is the horizon's distance, checked above, plus a part of its own: that part's square)
        const float wantPart = want - wanted(off + 8), gotPart = got - block.toHorizon;
        return std::fabs(wantPart * wantPart - gotPart * gotPart) <= bound;
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    return run(
        argc, argv,
        [](const Case& k) {
            auto& sky = at<gsys::RmSkyGround>(k.a[0]);
            block(&sky.GetDimsBlock());
            for (int i = 0; i < 3; i++) block(&sky.pFogSettings[i].GetAtmosphereBlock());
            gsys::UpdateSkyAtmosphere(sky, k.a[1], at<nn::util::MatrixRowMajor4x3f>(k.a[2]), bf(k.a[3]), bf(k.a[4]));
            for (int i = 0; i < 3; i++) {
                const auto& view = sky.pFogSettings[i];
                floats(view.cameraRadius), floats(view.unkB74);
                const auto& block = at<gsys::SkyAtmosphereBlock>(u(sky.pFogSettings[i].GetAtmosphereBlock().GetMemberAddress(0)));
                floats(block.toSun), floats(&block.sunColor, 12), floats(block.groundTransparency);
            }
        },
        rounded, [](const Case&) { return at<uint32_t>(kData + 16) != 0; });
}
