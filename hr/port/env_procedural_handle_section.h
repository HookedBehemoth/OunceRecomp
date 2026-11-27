// Verified against 0x8049541c .. 0x80495484, 0x80495cd4 .. 0x80495f10, 0x80496b7c .. 0x80496bd0, 0x80496e10 .. 0x80496e64, 0x804970f0 .. 0x80497108, 0x80497580 .. 0x804975e8 by line on 2026-11-27: 0 deviations fixed
// scene_env_procedural_update 0x80494700, phase 0, 0x8049541c..0x80495f0c: the handle section.
//   s8 = 0 (0x80495424); H = env_param_handle_acquire (hr/port/env_param_handle.cpp); none → done
//   loop 2 over f_804946a0(H+0x150) (env_procedural_light_slots) when H+0x150 is set (else straight to the release)
//   s8 = walk_e838(H150, b3ab).b+0x346 != 0 ? 1 : 0                                   (0x80495cd4..0x80495d04)
//   N = walk_e838(H150, b3c5) (f_80839480 parent); scene_env_height_map_params(G f+0x2a0, item+0x1a0, item+0x1b0,
//     N+0x168, [b68] ? h[[b68]+0x2895] : 0); scene_env_height_map_params_b(G f+0x2a0, sp+0xa0, x29-0x58, N+0x168),
//     its two 16-byte results to [[scene+0xc50]+0x1250] +0x1d0 / +0x1e0                 (0x80495d08..0x80495d74)
//   w20 = the hash table lookup of 0xaae0bd8b in *[g_84c9e180]                           (0x80495d78..0x80495e4c,
//     table 1: b+0x16 of the value; table 2: vfunc +0x20 >= 1 → w[[obj+0x28]], else 0)   0x80497580..0x804975e4)
//   M = walk_e838(H150, b3cc); i = scene w+0x153c; i == 4 → ((w20 | (b[[g_84c9e898]+0x4d2] & 8) >> 3) & 1) ? 3 : M w+0x334
//   [c10] b+0x20 = i != 1, b+0x25 = i == 2, b+0x26 = i != 3,
//   b+0x2c = (e34 & 0x20) ? (e34 >> 6) & 1 : (e20 >> 23) & 1                              (0x80495e50..0x80495ee8)
//   the release (0x80495eec)
// Returns s8, which 0x80495f28 keeps at sp+0x44 and 0x80498100 stores at item+0x3c (c6 +0x22c).
//
// Callers: env_procedural_update. Fields read (owner): H (game logic), the H+0x150 nodes b+0x3aa/+0x3ab/+0x3c5/
// +0x3cc, b+0x346, w+0x334, q+0x168 (file), G f+0x2a0 (game logic: the player y), [b68] h+0x2895 (engine: fluid),
// T (game logic: a named-flag table), [g_84c9e898] b+0x4d2 (game logic), scene w+0x153c, w+0xe34, q+0xe20 (game
// logic).
#pragma once

#include "port/env_types.h"

namespace hr::port {

float env_procedural_handle_section(EnvScene& scene, EnvItem& item, const EnvGlobals& globals,
                                    const EnvMem<0x300>* g);

/// 0x80495d78..0x80495e4c: the value of key 0xaae0bd8b
uint32_t env_hash_lookup_aae0bd8b(const EnvHashTable* t);

}  // namespace hr::port
