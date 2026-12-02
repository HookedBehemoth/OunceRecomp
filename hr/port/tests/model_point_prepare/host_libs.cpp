// gsys::PrepareModelPoint (libs/src/gsys/gsys_ModelPoint.cpp) against the engine's f_835afb50 (emu.py): which units update
// their spheres, the units' states. Exact.
// Build and run: LIBS=1 hr/port/tests/run.sh model_point_prepare [seed]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "gsys/gsys_ModelComponent.h"
#include "gsys/gsys_ShapeCull.h"

namespace {
FILE* f;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
std::string g_calls;
struct Model final : gsys::CullModelUnit {
    char index = 0;
    bool isDefault = false;
    void UpdateShapeSpheres() override {
        if (isDefault) gsys::CullModelUnit::UpdateShapeSpheres();
        else g_calls += index;
    }
};
}  // namespace

// (the query buffers' functions are not ported; no case reaches them)
namespace gsys {
void FinalizeQueryBuffer(QueryBlock&) { std::abort(); }
void InitializeQueryBuffer(QueryBlock&, u64, const agl::detail::MemoryPool*, u64, u32) { std::abort(); }
}  // namespace gsys

// (a shape block's buffer calls; no case reaches them)
namespace nn::gfx::detail {
void* MapBufferHandle(void*) { std::abort(); }
void FlushBufferHandle(void*, isize, usize) { std::abort(); }
void InvalidateBufferHandle(void*, isize, usize) { std::abort(); }
}  // namespace nn::gfx::detail

int main(int argc, char** argv) {
    if (argc < 2 || !(f = std::fopen(argv[1], "rb"))) return 2;
    const uint32_t n = get<uint32_t>();
    uint32_t bad = 0;
    for (uint32_t c = 0; c < n; c++) {
        Model models[4];
        gsys::ModelListUnit units[4];
        gsys::ModelList list;
        f32 other[4];
        list.pointUnitCount = get<uint8_t>(), list.pPointUnits = units;
        for (int i = 0; i < 4; i++) {
            models[i].index = (char)i, models[i].pSphere = get<uint8_t>() ? models[i].inlineSphere : other;
            models[i].state = get<uint16_t>(), models[i].isDefault = get<uint8_t>();
            units[i].pPrepare = &models[i];
        }
        g_calls.clear();
        gsys::PrepareModelPoint(list);
        std::string want(get<uint8_t>(), 0);
        rd(want.data(), want.size());
        bool ok = want == g_calls;
        for (auto& m : models) ok &= m.state == get<uint16_t>();
        if (!ok) std::printf("case %u differs\n", c);
        bad += !ok;
    }
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
