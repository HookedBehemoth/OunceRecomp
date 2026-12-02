// gsys::CloudScroll::Update (libs/src/gsys/gsys_CloudScroll.cpp) and gsys::WriteViewProjectionTextures
// (gsys_ProjectionShadow.cpp) on the arenas of emu.py, in place: the casts in order and every word of the arena; a
// tolerance only for the scroll's computed floats. A fraction next to 0 or 1 is counted apart (a knife edge).
// Build and run: LIBS=1 hr/port/tests/run.sh projection_textures [seed]
#include <sys/mman.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "../libs_compare.h"
#include "gsys/gsys_CloudScroll.h"
#include "gsys/gsys_SunShadow.h"
#include <cstdlib>
#include "gsys/gsys_Env.h"

// (the test never writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

namespace {
std::vector<uint64_t> g_casts;
FILE* fin;
void rd(void* p, size_t n) { if (n && std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); } }
template <class T> T get() { T v; rd(&v, sizeof v); return v; }
float F(uint32_t w) { float f; std::memcpy(&f, &w, 4); return f; }
}  // namespace

const void* agl::utl::CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    g_casts.push_back(type.pId == &gsys::CloudLayerParamTypeId ? reinterpret_cast<uint64_t>(pObject) : 0);
    return reinterpret_cast<const void* const*>(pObject)[1];
}

int main(int argc, char** argv) {
    if (argc < 2 || !(fin = std::fopen(argv[1], "rb"))) return 2;
    const auto n = get<uint32_t>();
    const auto base = get<uint64_t>();
    const auto size = get<uint32_t>();
    void* mem = reinterpret_cast<void*>(base);
    if (mmap(mem, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != mem) return 2;
    std::vector<uint32_t> after(size / 4), libs(size / 4);
    uint32_t bad = 0, inexact = 0, edges = 0;
    for (uint32_t c = 0; c < n; c++) {
        const auto op = get<uint32_t>();
        const auto w0 = get<float>(), w1 = get<float>();
        rd(mem, size);
        std::vector<uint64_t> want(get<uint32_t>());
        rd(want.data(), 8 * want.size());
        rd(after.data(), size);
        g_casts.clear();
        if (op == 0) {
            reinterpret_cast<gsys::CloudScroll*>(base)->Update(*reinterpret_cast<gsys::CloudWind*>(base + 0x200));
        } else {
            // (the block is only read: the engine's virtual call does nothing)
            const auto& block = *reinterpret_cast<const agl::UniformBlock*>(base + 0x1400 + 0x3e0);
            gsys::WriteViewProjectionTextures(block, *reinterpret_cast<nn::util::MatrixRowMajor4x3f*>(base + 0x2000),
                                              *reinterpret_cast<nn::util::MatrixRowMajor4x3f*>(base + 0x2040), w0, w1);
        }
        std::memcpy(libs.data(), mem, size);
        int r = g_casts != want ? 2 : 0;
        bool edge = false;
        for (uint32_t i = 0; i < libs.size() && r != 2; i++) {
            if (libs[i] == after[i]) continue;
            const uint32_t o = 4 * i;
            const bool fraction = o == 0x24 || o == 0x28, phase = o == 0x88 || o == 0xe8 || o == 0x148;
            const bool computed = op == 0 && (fraction || phase);
            const float period = fraction ? 1.0f : 6.2831855f, d = std::fabs(F(libs[i]) - F(after[i]));
            if (computed && libs_compare::near(libs[i], after[i])) r = 1;
            else if ((fraction || phase) && op == 0 && std::fabs(d - period) < 1e-4f &&
                     std::fabs(F(libs[i]) - period * std::round(F(libs[i]) / period)) < 1e-4f) edge = true, r = 1;
            else r = 2;
        }
        edges += edge, bad += r == 2, inexact += r == 1;
        if (r == 2 && bad < 5) {
            std::printf("case %u op %u%s\n", c, op, g_casts != want ? " casts" : "");
            for (uint32_t i = 0; i < libs.size(); i++)
                if (libs[i] != after[i]) std::printf("  +%04x libs %08x engine %08x\n", 4 * i, libs[i], after[i]);
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("knife edges: %u\n", edges);
    return bad != 0;
}
