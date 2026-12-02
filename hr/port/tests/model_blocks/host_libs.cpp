// gsys::CalculateModelShapes (libs/src/gsys/gsys_ModelBlocks.cpp) against the engine's shape_world_write_units (emu.py):
// the calls in order. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh model_blocks [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_ModelBlocks.h"
#include "nn/g3d/g3d_SkeletonObj.h"

namespace {
constexpr int kN = 5;
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
struct Call { uint32_t kind, a, b, c; };
std::vector<Call> g_calls;
nn::g3d::ShapeObj g_shapes[kN];
nn::util::MatrixColumnMajor4x3f g_world[8];
template <class T> void poke(void* p, size_t offset, const T& v) { std::memcpy(static_cast<uint8_t*>(p) + offset, &v, sizeof v); }
uint32_t shape_of(const nn::g3d::ShapeObj* p) { return (uint32_t)(p - g_shapes); }
}  // namespace
namespace nn::g3d {
void ShapeObj::CalculateShape(u32 view, const nn::util::MatrixColumnMajor4x3f& m, u32 copy) {
    g_calls.push_back({4, shape_of(this), (uint32_t)(&m - g_world) | view << 16, copy});
}
void ShapeObj::CalculateBlendShape(u32 copy) const { g_calls.push_back({5, shape_of(this), copy, 0}); }
}

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0;
    nn::g3d::SkeletonObj skeleton;
    skeleton.Initialize(nullptr, g_world);
    for (uint32_t c = 0; c < n; c++) {
        g_calls.clear();
        gsys::ModelUnit unit;
        unit.shapeCount = get<uint8_t>(), unit.modelFlags = get<uint8_t>(), unit.pShapeEntries = g_shapes, unit.pSkeleton = &skeleton;
        const uint8_t copy = get<uint8_t>();
        nn::g3d::ResShape res[kN];
        for (int k = 0; k < kN; k++) {
            poke(&g_shapes[k], 0, &res[k]), poke(&g_shapes[k], 0xd, get<uint8_t>()), poke(&g_shapes[k], 8, get<uint32_t>());
            res[k].vertexSkinCount = get<uint8_t>(), res[k].boneIndex = get<uint16_t>();
        }
        gsys::CalculateModelShapes(unit, copy);
        std::vector<Call> calls(get<uint32_t>());
        rd(calls.data(), 16 * calls.size());
        const bool ok = calls.size() == g_calls.size() && (calls.empty() || !std::memcmp(calls.data(), g_calls.data(), 16 * calls.size()));
        if (!ok && bad++ < 8) std::printf("case %u: %zu / %zu calls\n", c, g_calls.size(), calls.size());
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
