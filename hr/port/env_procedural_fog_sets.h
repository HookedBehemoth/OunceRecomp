// Verified against 0x80495f10 .. 0x804966c0, 0x804966c0 .. 0x80496b7c, 0x80496bd0 .. 0x80496ff4, 0x804970ac .. 0x804970f0, 0x80497154 .. 0x80497520, 0x80497c54 .. 0x804980f0, 0x80498b78 .. 0x80498f54, 0x8049903c .. 0x804990c4, 0x8049786c .. 0x8049789c by line on 2026-11-27: 0 deviations fixed, 1 listed
//   listed: env_procedural_fog_defaults: byte +0x07 of each record (sp+0xa7, +0x11b, +0x18f, +0x203, +0x277) is
//     never written (the stores cover +0..+6 and +8..+0x73), so the game copies stack garbage to [c50]+0xe37,
//     +0xeab, +0xf1f, +0xf93, +0x1007 (record 0's is byte 7 of scene_env_height_map_params_b's first output when
//     the handle section ran); the port leaves 0. Not knowable statically.
//   (the cold walks keep s0 / s1 across the casts in s9 / s10 or s10 / s11, the group index in sp+0x30 / w21 / w25,
//   the list head x0 in sp+0x30 / x22 / x27: no register loss on the parent paths)
// scene_env_procedural_update 0x80494700, phase 0, the fog-set steps (in call order):
//   env_procedural_fog_light    0x80495f10..0x804960e0: F = walk(P, b1d6).q+0x38 (P = [[scene+0xd28]+0x150]);
//                               item+0x160..+0x17c blended toward F's light colour by scene f+0xdd4
//   env_procedural_fog_defaults 0x804960e4..0x80496248: five 0x74-byte fog records on the stack (sp+0xa0 + k*0x74)
//   env_procedural_fog_records  loop 3, 0x80496250..0x80496650 (+ cold 0x80496cec.., 0x80496d54.., 0x80496e64..,
//                               0x8049718c.., 0x804971d4.., 0x8049721c.., 0x80497264.., 0x80497378.., 0x804973c0..,
//                               0x80497408.., 0x8049786c..0x80497898): over f_80499730(P), called once more first
//                               (0x80496290, result unused); loop 4, 0x804966c0..0x80497c58: the same over
//                               f_804946a0(H+0x150) inside a second handle acquire / release (0x80496654.., 0x80497c68)
//   env_procedural_fog_blend    0x80497c8c..0x80498094: record 4 blended toward F2 = walk(P, b1d6).q+0x38's fog
//                               words by f+0xdd4 (clamped to [0, 1] for the colours, raw for the densities, which
//                               blend in the 10^x domain through powf / log10f)
//   then the five records copied to [scene+0xc50] +0xe30, +0xea4, +0xf18, +0xf8c, +0x1000 (0x80498098..0x804980ec)
//
// Callers: env_procedural_update. Fields read (owner):
//   P b+0x1d6, its q+0x38 node F: b+0x91..+0x9c, f+0x38, +0x3c..+0x48, +0x4c..+0x58, +0x5c, +0x60, +0x64, +0x68,
//   +0x6c, +0x70..+0x7c, +0x80, +0x84, +0x88 (file); the list nodes: the same plus b+0x90, w+0x8c (file);
//   scene f+0xdd4 (game logic: the blend weight); item f+0x160..+0x17c (this function, last frame's values)
#pragma once

#include "port/env_types.h"

namespace hr::port {

using EnvFogRecord = EnvMem<0x74>;

void env_procedural_fog_light(EnvScene& scene, EnvItem& item);
void env_procedural_fog_defaults(EnvFogRecord rec[5]);
void env_procedural_fog_records(EnvFogRecord rec[5], const EnvParamGroup* head);
void env_procedural_fog_blend(EnvScene& scene, EnvFogRecord rec[5]);
void env_procedural_fog_store(EnvScene& scene, const EnvFogRecord rec[5]);

}  // namespace hr::port
