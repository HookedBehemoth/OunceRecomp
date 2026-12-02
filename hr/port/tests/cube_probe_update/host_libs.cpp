// Compares agl::env::CubeProbeCopy::Update (libs/src/agl/agl_CubeMap.cpp) with the engine's 0x80354390 from emu.py, in
// place. Every word is compared exactly, except the blended position: the engine blends a + w * (b - a) with one
// rounding at the end, libs rounds the product and the sum, so they are at most one rounding (2^-24) of the product plus
// two of the sum apart. The product is read from the values before the step.
// Stand-ins, logged: the mutex and the release of a capture (ReleaseCubeEntry).
// Coverage 207 / 215 (the rest: lists of fewer than two cubes, which the start rules out). 166 of 187 planted bugs
// noticed; the other 21 change no result here (the list walked from the other end, UpdateUnitPosition's early exits and
// result, which env_cube_unit_position tests).
// Build and run: LIBS=1 hr/port/tests/run.sh cube_probe_update [seed]
#include "port/tests/arena.h"

#include "agl/agl_CubeMap.h"

using namespace arena;
using agl::env::CubeProbeCopy;

enum Tag : uint32_t { T_LOCK = 1, T_UNLOCK, T_RELEASE };
static float g_before[3];

namespace agl::env {
void CubeUnitPoolMutex::Lock() { next(T_LOCK, {u(this)}); }
void CubeUnitPoolMutex::Unlock() { next(T_UNLOCK, {u(this)}); }
void ReleaseCubeEntry(CubeEntry& entry, bool keep) { next(T_RELEASE, {u(&entry), keep}); }
}  // namespace agl::env

static bool close(const Case& k, uint32_t off) {
    auto& copy = at<CubeProbeCopy>(k.a[0]);
    const uint64_t address = kData + off;
    if (address < u(copy.blendedPosition) || address >= u(copy.blendedPosition) + 12) return false;
    const uint64_t i = (address - u(copy.blendedPosition)) / 4;
    const float want = wanted(off), got = copy.blendedPosition[i];
    const float product = std::fabs(want - g_before[i]);
    return std::fabs(got - want) <= (product + 2 * std::fabs(want)) / 16777216.0f * 1.0001f;   // (the product is a rounded number itself)
}

int main(int argc, char** argv) {
    g_exact = true;
    return run(argc, argv, [](const Case& k) {
        auto& copy = at<CubeProbeCopy>(k.a[0]);
        for (int i = 0; i < 3; i++) g_before[i] = copy.blendedPosition[i];
        copy.Update(at<float[3]>(k.a[1]));
    }, close);
}
