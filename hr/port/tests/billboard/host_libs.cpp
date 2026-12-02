// The libs/ variant of the billboard bone matrix: runs nn::g3d::SkeletonObj::CalculateBillboardMtx (libs/src/g3d/
// g3d_SkeletonObj.cpp) on the cases emu.py wrote and compares the matrix with the engine's shape_billboard_matrix
// 0x814ffe20. The skeleton is the engine's layout built from the case's bone. The engine inverts with a reciprocal
// estimate and normalizes with reciprocal square root estimates (two refinement steps each), libs divides and takes
// square roots: the floats are a tolerance apart, absolutely so near zero (translations up to ~100 cancelling).
// Build and run: LIBS=1 hr/port/tests/run.sh billboard [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "nn/g3d/g3d_SkeletonObj.h"
#include "port/tests/libs_compare.h"

namespace {

template <typename T>
void Poke(void* pObject, size_t offset, const T& value) {
    std::memcpy(static_cast<uint8_t*>(pObject) + offset, &value, sizeof value);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t sz) { if (std::fread(p, sz, 1, f) != 1) std::exit(2); };
    libs_compare::tolerance = 1e-4f;
    libs_compare::absolute = 2e-3f;
    constexpr int kBones = 4;
    uint32_t n = 0, bad = 0, inexact = 0;
    uint32_t perMode[8] = {}, badMode[8] = {};
    rd(&n, 4);
    for (uint32_t ci = 0; ci < n; ci++) {
        uint16_t flags;
        uint32_t bone, combine;
        nn::util::MatrixColumnMajor4x3f camera, world, want;
        nn::util::Float2 direction;
        rd(&flags, 2); rd(&bone, 4); rd(&combine, 4);
        rd(&camera, sizeof camera); rd(&world, sizeof world); rd(&direction, sizeof direction);
        rd(&want, sizeof want);

        nn::g3d::ResBone bones[kBones];
        nn::g3d::BoneBillboardState states[kBones];
        nn::util::MatrixColumnMajor4x3f worlds[kBones] = {};
        bones[bone].flags = flags;
        states[bone].rotation[1] = {direction.x, direction.y, 0.0f, 0.0f};
        worlds[bone] = world;
        // The engine's skeleton: +0x10 the bones, +0x18 the billboard states, +0x20 the world matrices.
        nn::g3d::SkeletonObj skel;
        Poke(&skel, 0x10, static_cast<const nn::g3d::ResBone*>(bones));
        Poke(&skel, 0x18, static_cast<const nn::g3d::BoneBillboardState*>(states));
        Poke(&skel, 0x20, static_cast<const nn::util::MatrixColumnMajor4x3f*>(worlds));

        nn::util::MatrixColumnMajor4x3f got = {};
        skel.CalculateBillboardMtx(&got, camera, static_cast<int32_t>(bone), (combine & 1) != 0);

        std::vector<uint32_t> g(16), w(16);
        std::memcpy(g.data(), &got, sizeof got);
        std::memcpy(w.data(), &want, sizeof want);
        const int mode = flags & 7;
        perMode[mode]++;
        const int r = libs_compare::compare_floats(g, w);
        if (r == 1) inexact++;
        if (r == 2) {
            badMode[mode]++;
            if (bad++ < 10) {
                std::printf("case %u differs (mode %d, combine %u):\n", ci, mode, combine & 1);
                for (int i = 0; i < 16; i++) {
                    float a, b;
                    std::memcpy(&a, &g[i], 4);
                    std::memcpy(&b, &w[i], 4);
                    std::printf(" %g/%g", a, b);
                }
                std::printf("\n");
            }
        }
    }
    std::printf("per mode (cases / beyond):");
    for (int m = 2; m < 8; m++) std::printf(" %d: %u / %u", m, perMode[m], badMode[m]);
    std::printf("\n");
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
