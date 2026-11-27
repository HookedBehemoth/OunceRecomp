// Verified bitwise 2026-11-27: every float operation on math/a64_arith.h in the code's operand order (NaN results A64's;
// the host gave 0xffc00000 where the engine gives the default NaN 0x7fc00000, about 117 of 50000 cases a seed);
// tests/lod_table_write seeds 1..3, 50000 cases each: 0 differ.
// Verified against model_lod_table_write 0x80516d50..0x80516efc by line on 2026-11-27: 0 deviations fixed
//
// model_lod_table_write 0x80516d50 (108 instructions, 0x80516d50..0x80516efc, whole): the model's LOD distance D
// into Q+0x34 and every view's LOD table (T+0 = D, T+4 = 1, T+8 = 1 / (D - 1), or 1 when D == 1). Runs only when
// (Q flags & 0x20000001) == 1. With Q flags bit 5 clear, D = max(a · (r² · M+0x174 + M+0x16c · min(R, M+0x168)),
// r + b), a and b from k = the LOD count - (Q flags bit 22) (docs/graphics/foliage.md "The writer of T+0 / T+4 /
// T+8"); with bit 5 set, D is a ramp from r + M+0x168 toward min(R, M+0x178) by M+0x170.
//
// Translation unit (I): the model unit's code (0x805132f0..), beside model_instance_setup 0x805134c0, its caller at
// 0x8051505c; model_probe_point_update 0x8050d9f0 calls it twice (0x8050e008, 0x8050e4e8).
//
// Inputs: M = [[g_84c9e740]+0x1e0], the model manager (f_80eed9f0's constants; b+0x184 from f_832dafd0: game logic);
// Q = [[unit+0x78]+0x18] (model/unit_info_lod.h); the unit's LOD count (+0x17) and view count (vfunc +0x228).
#pragma once

#include <bit>
#include <cstdint>

#include "port/model/shape_item_setup_types.h"
#include "port/model/unit_info_lod.h"
#include "port/model/view_param_set.h"

namespace hr::port::model {

/// M = [[g_84c9e740]+0x1e0], the model manager (0x2c0 bytes; f_80eed9f0 0x80eedb50..0x80eedb88 sets the values
/// noted, no other float store found)
struct LodManagerParams {
    float lod_far = 0;          // +0x168: 500: min(R, it) in the size term; r + it starts the ramp
    float lod_radius_scale = 0; // +0x16c: 0.1: scales min(R, +0x168)
    float lod_ramp = 0;         // +0x170: 0.1: the ramp's factor
    float lod_area_scale = 0;   // +0x174: 0.02: scales r²
    float lod_ramp_limit = 0;   // +0x178: 2000: min(R, it) ends the ramp
    float lod_offset = 0;       // +0x17c: 20: b (k <= 3)
    float lod_scale = 0;        // +0x180: 0.6: a (k >= 3)
    uint8_t lod_offset_mode = 0;   // +0x184: == 1: b by Q+0x94 (f_832dafd0 sets it from a bool)
};

inline constexpr float kLodScaleMany = std::bit_cast<float>(0x3e99999au);       // g_83e6103c: 0.3 (k > 3)
inline constexpr float kLodOffsetType1 = std::bit_cast<float>(0x3e4ccccdu);     // g_83e60998: 0.2 (Q+0x94 == 1)
inline constexpr float kLodOffsetType2 = std::bit_cast<float>(0x3eb33333u);     // g_83e60ce4: 0.35 (Q+0x94 == 2)
constexpr int32_t kLodCountScaled = 3;   // k >= this: a = M+0x180 (k == 3) or M+0x180 · 0.3 (k > 3)

/// model_lod_table_write 0x80516d50 (M, unit; Q = [[unit+0x78]+0x18])
void model_lod_table_write(const LodManagerParams& m, ModelUnitSetup& unit, UnitInfoLod& q);

}  // namespace hr::port::model
