// The libs/ variant of host.cpp: tera::CalcMipLevels (libs/src/tera/tera_NormalMap.cpp, which hr/terrain.cpp calls)
// against the engine's texture_mip_chain_draw from emu.py: the event log the levels imply, expanded as host.cpp does
// (integers and the LOD floats; exact, the LOD within tolerance).
// Build and run: LIBS=1 hr/port/tests/run.sh terrain_mip_levels [seed]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "port/tests/libs_compare.h"
#include "tera/tera_NormalMap.h"

namespace {
struct Ev {
    uint32_t id, v[7];
    bool operator==(const Ev& o) const {
        if (id != o.id) return false;
        for (int i = 0; i < 7; i++)
            if (v[i] != o.v[i] && !(((id == 2 && i >= 1 && i < 4) || (id == 4 && i == 0)) && libs_compare::near(v[i], o.v[i]))) return false;
        return true;
    }
};
uint32_t fb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, draws = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        uint16_t w, h, d, type; uint8_t levels, pad; uint32_t w10, dev, ne;
        rd(&w, 2); rd(&h, 2); rd(&d, 2); rd(&levels, 1); rd(&pad, 1); rd(&type, 2); rd(&w10, 4); rd(&dev, 4);
        rd(&ne, 4);
        std::vector<Ev> got(ne);
        for (auto& e : got) rd(&e, sizeof e);

        std::vector<tera::MipLevelDesc> lv(256);
        const uint32_t nl = tera::CalcMipLevels(w, h, d, levels, static_cast<nvn::TextureTarget>(type), lv.data());
        std::vector<Ev> want;
        const uint32_t bar = (dev & 2) ? 0x112u : 0x12u;
        for (uint32_t i = 0; i < nl; i++) {
            const tera::MipLevelDesc& L = lv[i];
            const float fw = (float)L.width, fh = (float)L.height;
            want.push_back({2, {0, fb(fh > 0 ? 0.0f : fh), fb(fw), fb(fh > 0 ? fh : 0.0f)}});
            if (w10) want.push_back({1, {bar}});
            const uint32_t lod = fb(L.srcLod);
            for (uint32_t k = 0; k < L.layers; k++) {
                const uint32_t lvl = L.level & 0xff, lay = k & 0xffff;
                switch (type) {
                case 1: want.push_back({3, {lod, 0, 0, 0, lvl, lay, lod}}); break;
                case 2: want.push_back({4, {fb((float)k / (float)L.layers), lod, 0, 0, lvl, lay, lod}}); break;
                case 4: want.push_back({5, {lod, 0, k, 0, lvl, lay, lod}}); break;
                case 8: want.push_back({6, {lod, 0, k, 0, lvl, lay, lod}}); break;
                case 9: want.push_back({7, {lod, 0, k / 6, k % 6, lvl, lay, lod}}); break;
                default: break;
                }
                want.push_back({8, {lvl, lay, lod, lod}});
            }
        }
        if (nl) want.push_back({1, {bar}});
        // the engine's s1 for type 1 and w3 / w4 / s1 where the callee takes none are not arguments: masked
        for (auto& e : got) {
            if (e.id == 3) e.v[1] = e.v[2] = e.v[3] = 0;
            if (e.id == 4) e.v[2] = e.v[3] = 0;
            if (e.id == 5 || e.id == 6) e.v[1] = e.v[3] = 0;
            if (e.id == 7) e.v[1] = 0;
            if (e.id >= 3 && e.id <= 7) draws++;
        }
        if (got != want && bad++ < 10)
            std::printf("case %u differs: w %u h %u d %u levels %u type %u (engine %zu events, libs %zu)\n", c, w, h, d,
                        levels, type, got.size(), want.size());
    }
    std::printf("%u cases (%u draws), %u differ\n", n, draws, bad);
    return bad != 0;
}
