// Verified against 0x80494fa0 .. 0x804950d4, 0x804950d4 .. 0x8049541c, 0x80495734 .. 0x80495768, 0x80495964 .. 0x80495a74, 0x80495ad8 .. 0x80495af8, 0x80495b54 .. 0x80495c2c, 0x80495864 .. 0x8049586c, 0x80497550 .. 0x80497580, 0x80497814 .. 0x80497860, 0x80499474 .. 0x8049948c by line on 2026-11-27: 1 deviation fixed
//   fminnm_a64 (0x804952d8, 0x8049530c): FPMinNum's rule (a quiet NaN against a non-quiet-NaN becomes +inf; a
//     signalling NaN propagates quieted), was "any NaN loses"
// scene_env_procedural_update 0x80494700, the phases other than 0 (a1 w+0x10 selects; hr/port/env_procedural_update.cpp
// dispatches):
//   phase 1  0x804950d4..0x80495418 (+ cold 0x80495734..0x80495a08, 0x80495a2c..0x80495a70, 0x80495af4..0x80495af8,
//            0x80495b8c..0x80495c28, 0x80497550..0x8049757c, 0x80497814..0x8049785c, 0x80499474..0x80499488):
//            scene_env_procedural_lights; the frame shadow record's light set (+0x5f8 → +0x100) from [scene+0x9a8];
//            f_8048fee0; f_831b0320 when [scene+0xef8]; the shadow record's split distances (+0x4d0..+0x4e4) from
//            the cascade record ([scene+0xb28] + idx*0x7408 f+0x7358 / +0x7364), the caster (vfunc +0x30 / +0x20)
//            and the light list (frame+0x168 f+0x1008..+0x10a8); scene f+0xd8c; the view's f_8007b3c0 setup when
//            frame b+0x190c & 3; the "Dm_SY_Ocarina" event check ([c10] b+0x27, f+0x30, f+0x34; [b68] w+8 bit 13)
//   phase 2  0x80494fa0..0x804950c8 (+ cold 0x80495a18..0x80495a28, 0x80495ad8..0x80495af0, 0x80495b54..0x80495b88):
//            frame b+0x2ee2 bits 0/1 from the view state [view+0x600], scene b+0xe23, b+0x15f1, b+0x15f2; the
//            frame view record (+0x1b70, 0x53d8 bytes) w+4 |= 0x16 with bit 9 cleared; the frame+0x3280 record
//            (index sb[view+0x54df]) b+0x810 bit 0 cleared
// None of them writes the item's c6 words (phase 1's scene_env_procedural_lights writes item+0x20.. through its
// hook; U which words).
//
// Fields read (owner): the scene's light state [+0x9a8] f+0x128..+0x1a0 (game logic), scene f+0xd84..+0xd9c
// (game logic), the frame's records (engine), the view state (engine), [c98] f+0xad0 / +0xaf0, the event name
// (*[g_84c9e090] → +0x68: the running cutscene, game logic), [frame+0x1a58] b+0x10e0, f+0x208, f+0x268 (game logic).
#pragma once

#include <cstdint>

#include "port/env_types.h"

namespace hr::port {

void env_procedural_phase1(EnvScene& scene, EnvFrame& frame, EnvView& view, uint32_t idx, const EnvGlobals& globals);
void env_procedural_phase2(EnvScene& scene, EnvFrame& frame, EnvView& view, uint32_t idx);

}  // namespace hr::port
