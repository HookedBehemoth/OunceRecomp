// Verified against 0x80494d40 .. 0x80494fa0, 0x8049576c .. 0x80495814, 0x8049586c .. 0x804958bc, 0x80495afc .. 0x80495b10, 0x80495b48 .. 0x80495b54, 0x804972ac .. 0x804972e0, 0x804975e8 .. 0x80497624 (loop 1); 0x80495484 .. 0x804956c4, 0x80495814 .. 0x80495864, 0x804958bc .. 0x80495964, 0x80495b10 .. 0x80495b24, 0x80495ccc .. 0x80495cd4, 0x804974ec .. 0x80497520, 0x8049765c .. 0x8049768c (loop 2) by line on 2026-11-27: 0 deviations fixed
//   (the guard-init blocks 0x804976c4.., 0x8049776c.. etc. only set the type static once: no effect on results)
// scene_env_procedural_update 0x80494700, phase 0, the light slot loops:
//   loop 1  0x80494d40..0x80494f9c (+ cold 0x8049576c.., 0x804957c0.., 0x8049586c.., 0x80495afc.., 0x80495b48..,
//           0x804972ac.., 0x804975e8..0x80497658): over f_80499730(P) (P = [[scene+0xd28]+0x150]); f_80499730 is
//           called once more (result unused, 0x80494d8c) after the first group is chosen
//   loop 2  0x80495484..0x804956c0 (+ cold 0x80495814.., 0x804958bc.., 0x80495910.., 0x80495b10.., 0x80495ccc..,
//           0x804974ec.., 0x8049765c..0x80497688): over f_804946a0(H+0x150) inside the handle section (no extra call)
// Each node n (groups last to first, nodes in order):
//   i  = walk(n, b90).w+0x8c (sign-extended)
//   c1 = walk(n, b92).f+0x3c..+0x48 (f_831fa480, a float4 load), p1 = powf(10, fma(c1.w, 8, -7))
//   c2 = walk(n, b91).f+0x70..+0x7c,                               p2 = powf(10, fma(c2.w, 8, -7))
//   item+0xe0 + (2i) * 0x10:     { fma(1 - c2.rgb, p2, c1.rgb * p1), 0 }
//   item+0xe0 + (2i | 1) * 0x10: { walk(n, b9b).f+0x68, walk(n, b9c).f+0x38, 0, 0 }
// (c6 +0x2d0.. : the light slots of docs/graphics/blocks-environment.md)
//
// Callers: env_procedural_update (loop 1), env_procedural_handle_section (loop 2).
// Fields read: the nodes' b+0x90..+0x9c, w+0x8c, f+0x38, +0x3c..+0x48, +0x68, +0x70..+0x7c (file: parameters)
#pragma once

#include "port/env_types.h"

namespace hr::port {

void env_procedural_light_slots(EnvItem& item, const EnvParamGroup* head);

}  // namespace hr::port
