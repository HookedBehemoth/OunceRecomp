// Compares hr/port/model/probe_point_update.cpp's controller_floats (with controller_index_find) and
// probe_box_centre_point with the engine's results from emu.py. Build (repository root):
//   g++ -std=c++20 -O2 -ffp-contract=off -ffunction-sections -Wl,--gc-sections -Ihr
//       hr/port/tests/probe_point_update/host.cpp hr/port/model/probe_point_update.cpp
//       hr/port/foliage/param_id_lookup.cpp -o host
// (--gc-sections drops model_probe_point_update and so its hooks; the two functions reach none.)
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "port/model/probe_point_update.h"

using namespace hr::port::model;

static uint32_t bits(float f) { return std::bit_cast<uint32_t>(f); }

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    FILE* lf = std::fopen(argv[1], "rb");
    FILE* pf = std::fopen(argv[2], "rb");
    if (!lf || !pf) return 2;
    uint32_t n = 0, n2 = 0;
    if (std::fread(&n, 4, 1, lf) != 1 || std::fread(&n2, 4, 1, pf) != 1 || n != n2) return 2;
    constexpr int kMaxCap = 16, kMaxData = 8;
    uint32_t bad = 0, found = 0;
    for (uint32_t c = 0; c < n; c++) {
        uint32_t cap; uint8_t enull, dnull; ControllerIndexEntry slots[kMaxCap]; int32_t count; float data[kMaxData];
        uint32_t want[6];
        if (std::fread(&cap, 4, 1, lf) != 1 || std::fread(&enull, 1, 1, lf) != 1 || std::fread(&dnull, 1, 1, lf) != 1 ||
            std::fread(slots, 8, kMaxCap, lf) != (size_t)kMaxCap || std::fread(&count, 4, 1, lf) != 1 ||
            std::fread(data, 4, kMaxData, lf) != (size_t)kMaxData || std::fread(want, 4, 6, lf) != 6)
            return 2;
        ModelControllerParams p;
        p.floats.count = count;
        p.floats.data = dnull ? nullptr : data;
        p.float_index.entries = enull ? nullptr : slots;
        p.float_index.capacity = cap;
        const ControllerFloats f = controller_floats(p);
        const uint32_t got[6] = {bits(f.instance_param[0]), bits(f.instance_param[1]), bits(f.instance_param[2]),
                                 bits(f.instance_param[3]), bits(f.lod_max_level_dist_scale),
                                 bits(f.lod_start_dist_coef)};
        for (int k = 0; k < 6; k++) found += want[k] != 0x3f800000;
        if (std::memcmp(got, want, sizeof got) != 0) {
            if (bad++ < 10) std::printf("lookup %u: cap %u: got %08x %08x want %08x %08x\n", c, cap, got[4], got[5], want[4], want[5]);
        }

        uint32_t in[18], pw[3];
        if (std::fread(in, 4, 18, pf) != 18 || std::fread(pw, 4, 3, pf) != 3) return 2;
        ProbeActor a;
        std::memcpy(a.translation, &in[0], 12);
        std::memcpy(a.rows, &in[3], 36);
        std::memcpy(a.box_min, &in[12], 12);
        std::memcpy(a.box_max, &in[15], 12);
        float pt[3];
        probe_box_centre_point(a, pt);
        // (NaN results compare by class: the host's NaN payload rule is not A64's)
        for (int r = 0; r < 3; r++) {
            const uint32_t g = bits(pt[r]);
            const bool gn = std::isnan(pt[r]), wn = ((pw[r] >> 23) & 0xff) == 0xff && (pw[r] & 0x7fffff);
            if (gn ? !wn : g != pw[r]) {
                if (bad++ < 10) std::printf("point %u row %d: got %08x want %08x\n", c, r, g, pw[r]);
            }
        }
    }
    std::printf("%u cases, %u values found, %u differ\n", n, found, bad);
    return bad != 0;
}
