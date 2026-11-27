// The port side of the lod_table_write test: runs hr/port/model/lod_table_write.cpp on emu.py's cases and compares
// Q+0x34 and every view table (whole, the three written floats NaN-class equal) and Q's other bytes (unchanged).
// Build (repository root): g++ -std=c++20 -O2 -ffp-contract=off -Ihr hr/port/tests/lod_table_write/host.cpp
//   hr/port/model/lod_table_write.cpp -o /tmp/lodt && /tmp/lodt <cases.bin>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "port/model/lod_table_write.h"

using namespace hr::port::model;

static int32_t g_views = 0;
namespace hr::port::model {
int32_t model_view_count(ModelUnitSetup&) { return g_views; }
}

static constexpr int kTables = 5;

static float rd(const uint8_t* p, int off) { float f; std::memcpy(&f, p + off, 4); return f; }
static bool same(float a, float b) {
    if (std::isnan(a) || std::isnan(b)) return std::isnan(a) && std::isnan(b);
    uint32_t x, y; std::memcpy(&x, &a, 4); std::memcpy(&y, &b, 4); return x == y;
}

int main(int argc, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    uint64_t bad = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t m[0x20], q[0xa0], meta[5], tables[kTables * 0x100], q_out[0xa0], t_out[kTables * 0x100];
        if (std::fread(m, 1, sizeof m, f) != sizeof m || std::fread(q, 1, sizeof q, f) != sizeof q ||
            std::fread(meta, 1, 5, f) != 5 || std::fread(tables, 1, sizeof tables, f) != sizeof tables ||
            std::fread(q_out, 1, sizeof q_out, f) != sizeof q_out || std::fread(t_out, 1, sizeof t_out, f) != sizeof t_out)
            return 2;
        LodManagerParams mp;
        mp.lod_far = rd(m, 0x00); mp.lod_radius_scale = rd(m, 0x04); mp.lod_ramp = rd(m, 0x08);
        mp.lod_area_scale = rd(m, 0x0c); mp.lod_ramp_limit = rd(m, 0x10); mp.lod_offset = rd(m, 0x14);
        mp.lod_scale = rd(m, 0x18); mp.lod_offset_mode = m[0x1c];
        UnitInfoLod info;
        info.display_radius = rd(q, 0x20); info.half_diagonal = rd(q, 0x24); info.lod_distance = rd(q, 0x34);
        std::memcpy(&info.flags, q + 0x88, 4); std::memcpy(&info.env_lod_mode, q + 0x94, 4);
        std::memcpy(&g_views, meta + 1, 4);
        std::vector<UnitViewTable> t(kTables);
        std::memcpy(t.data(), tables, sizeof tables);
        ModelUnitSetup unit;
        unit.lod_count = meta[0];
        unit.view_tables = t.data();
        model_lod_table_write(mp, unit, info);
        bool ok = same(info.lod_distance, rd(q_out, 0x34));
        if (std::memcmp(q, q_out, 0x34) != 0 || std::memcmp(q + 0x38, q_out + 0x38, 0xa0 - 0x38) != 0) ok = false;
        const uint8_t* got = reinterpret_cast<const uint8_t*>(t.data());
        for (int v = 0; v < kTables; v++) {
            const uint8_t* a = got + 0x100 * v; const uint8_t* b = t_out + 0x100 * v;
            for (int o = 0; o < 0xc; o += 4) ok = ok && same(rd(a, o), rd(b, o));
            ok = ok && std::memcmp(a + 0xc, b + 0xc, 0x100 - 0xc) == 0;
        }
        if (!ok) {
            if (bad < 10) std::printf("case %u differs: D port %08x engine %08x\n", i,
                                      [&] { uint32_t x; std::memcpy(&x, &info.lod_distance, 4); return x; }(),
                                      [&] { uint32_t x; std::memcpy(&x, q_out + 0x34, 4); return x; }());
            bad++;
        }
    }
    std::printf("%u cases, %llu differ\n", n, (unsigned long long)bad);
    return bad != 0;
}
