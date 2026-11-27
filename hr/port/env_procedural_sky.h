// Verified against 0x804947dc .. 0x80494bbc, 0x80495a74 .. 0x80495ad8, 0x80495c2c .. 0x80495c80 by line on 2026-11-27: 2 deviations fixed
//   env_procedural_sky_copy: kInfScale was the literal 3.12982e-20f = 0x1f13cd34, the code's g_83e60ccc is
//     0x1f13cd3b (all three constants now from their bits)
//   fmaxnm_a64 (0x80494b2c, 0x80494b64, 0x80494b68): FPMaxNum's rule (a quiet NaN against a non-quiet-NaN becomes
//     -inf; a signalling NaN propagates quieted), was "any NaN loses"
// scene_env_procedural_update 0x80494700, phase 0, the sky steps:
//   env_procedural_sky_copy  0x804947dc..0x80494a34 (+ cold 0x80495a74..0x80495a7c, 0x80495c2c..0x80495c7c): when
//                            [c98]+0xbc0 bit 2, the sky source [scene+0xc98] copied into [scene+0xca0] with the sun
//                            direction normalised and the fog ranges clamped, then sky_atmosphere_update on it
//   env_procedural_sky_fog   0x80494a50..0x80494bb8 (+ cold 0x80495a80..0x80495ad4): item+0x5f0..+0x64f (c6 +0x400..
//                            +0x45f) from [c98] when bc0 bits 2 and 6 and [c98+0x528] b+0, b+2 == 1, else defaults;
//                            then sky_atmosphere_update on [c98]
// Caller: env_procedural_update (hr/port/env_procedural_update.cpp).
//
// Fields read (owner):
//   [c98] (S): w+0xbc0, f+0x678/+0x698/+0x6b8, f+0x6c0..+0x6c8, f+0x6f0..+0x6fc, f+0x718, 16 B at +0x760/+0x788/
//     +0x7b0/+0x7d8/+0x800/+0x828/+0x850, f+0x860/+0x880/+0x8a0/+0x8c0/+0x8e0/+0x900/+0x920/+0x940/+0x960/+0x980/
//     +0x9a0, q+0x9c0, f+0x9c4/+0x9c8/+0x9cc, f+0xab0/+0xad0/+0xaf0, q+0x528 → b+0, b+2, f+0xb74     game logic / file
//   scene f+0xdb0, f+0xdbc, f+0xde8, w+0xe34                                                         game logic (wm_apply)
//   view b+0x54e0 (the camera record index), [view+0x18] f+0x228 / +0x22c                            engine
//   g_83e604ac 9.09e-14 (the length floor), g_83e60ccc 3.1298e-20 (the INF rescale), g_83e61200 0.9999988
#pragma once

#include <cstdint>

#include "port/env_types.h"

namespace hr::port {

/// 0x804947dc..0x80494a34; returns [c98]'s w+0xbc0 as reloaded after (C: 0x80494a30 / 0x804947e0)
uint32_t env_procedural_sky_copy(EnvScene& scene, EnvView& view, uint32_t idx);

/// 0x80494a50..0x80494bb8 (item already chosen; bc0 the value above)
void env_procedural_sky_fog(EnvScene& scene, EnvView& view, EnvItem& item, uint32_t idx, uint32_t bc0);

}  // namespace hr::port
