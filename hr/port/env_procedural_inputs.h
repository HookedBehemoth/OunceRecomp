// Verified against 0x80494bbc .. 0x80494d40, 0x80495a0c .. 0x80495a18, 0x80495b24 .. 0x80495b48, 0x80497520 .. 0x80497550 by line on 2026-11-27: 0 deviations fixed
//   (f_80494300 read; g_83ca3510 / g_83e60c64 / g_83e61318 checked by bits; s1 = 1.0 reaches 0x80494ca4 and
//   0x80495b2c on every path)
// scene_env_procedural_update 0x80494700, phase 0, 0x80494bbc..0x80494d3c (+ cold 0x80495a0c..0x80495a14,
// 0x80495b24..0x80495b44, 0x80497520..0x8049754c): the scalar inputs copied into the item.
//
//   item+0x3d0 = scene f+0xd94                         item+0x3d4 = *(b[scene+0x1544] == 1 ? scene+0x1540 : f_80494300(P))
//   item+0x3d8 = 1 / powf(item+0x3d4, 4)               item+0x3dc = scene f+0xef0
//   item+0x3e0/+0x3e4 = scene f+0xd78/+0xd7c, or when scene w+0xe34 bit 9: (e34 & 0x400) ? 1 : 0, (e34 & 0x800) ? 1 : 0
//   item+0xa0..+0xaf  = [scene+0xc58] +0x1c0..+0x1cf (the water surface)
//   item+0x50..+0x6f  = [scene+0xb68] +0x2860..+0x287f (the fluid grid: c6 +0x240..+0x25f, rank 6's +0x240/+0x244/
//                       +0x248 are its first three words)
//   item+0x90 = [b90]f+0x18 * f+0x28;  item+0x94 = (double(that) > 1e-5) ? 1 / that : 1e6
//   item+0x180/+0x184 = scene f+0xdcc/+0xdd0;  item+0x188 = walk(P, b1f1).f+0x15c * clamp(e58 * e5c / 1080, 0.5, 1);
//   item+0x18c = 0
// Also loads G = *[g_84c9e740] and its f+0x2a8 / f+0x2ac (kept on the stack: 0x80494bd4, stored at 0x80498334 /
// 0x80498340).
//
// Caller: env_procedural_update. Fields read (owner):
//   G f+0x2a8, f+0x2ac                      game logic (the player/focus object; f_832c4c40 0x832c6e1c writes +0x29c..)
//   scene f+0xd78, +0xd7c, +0xd94, +0xdcc, +0xdd0, +0xe58, +0xe5c, +0xef0, w+0xe34, b+0x1544, f+0x1540
//                                           game logic (scene_env_wm_apply 0x803da7d0 and others)
//   [scene+0xb68] +0x2860..+0x287f          engine (fluid_update 0x8048b8a0, C: 0x8048cb08..)
//   [scene+0xc58] +0x1c0..+0x1cf            engine (water_surface_sim_update 0x8048d9a0)
//   [scene+0xb90] f+0x18, f+0x28            U
//   P b+0x1b0 / f+0x134 (f_80494300), b+0x1f1 / f+0x15c   file (the procedural environment parameters)
//   g_83ca3510 double 1e-5, g_83e60c64 1e6, g_83e61318 1/1080
#pragma once

#include "port/env_types.h"

namespace hr::port {

struct EnvPlayerEarly {
    const EnvMem<0x300>* g = nullptr;   // sp+0x78
    float g2ac = 0;                     // sp+0x48
    float g2a8 = 0;                     // sp+0x4c
};

EnvPlayerEarly env_procedural_inputs(EnvScene& scene, EnvItem& item, const EnvGlobals& globals);

}  // namespace hr::port
