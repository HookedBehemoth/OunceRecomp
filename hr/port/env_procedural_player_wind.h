// Verified against 0x804982c0 .. 0x80498354 by line on 2026-11-27: 0 deviations fixed
//   (constants g_83e6094c / g_83e61430 / g_83e60144 / g_83e61388 checked by bits; x22 = frame there, from
//   ldp x25, x22, [sp, #0x88]; sp+0x48 / +0x4c / +0x78 not rewritten between 0x80494bd4 and here)
// scene_env_procedural_update 0x80494700, phase 0, 0x804982c0..0x80498350: the wind, the wind clock and the
// player words of the procedural struct (item = [scene+0x990] + view*0x8d0; c6 word = item offset + 0x1f0).
//
//   item+0x30 = scene f+0xddc     (c6 +0x220)            item+0x34 = scene f+0xde0  (c6 +0x224)
//   item+0x70 = scene f+0xdf8     (c6 +0x260: the wind speed; rank 6)
//   item+0x74..+0x7c = scene f+0xdec, +0xdf0, +0xdf4     (c6 +0x264..+0x26c: the wind direction)
//   item+0x304 = scene f+0xeb0    (c6 +0x4f4)
//   item+0xb0 = scene f+0xeb4     (c6 +0x2a0)            item+0xb4 = eb4 * (1/24) (c6 +0x2a4)
//   the clock: s0 = fma(df8 * (1/120), frame f+0x3b40, scene f+0xeb8); s2 = s0 > 10000 ? s0 + -10000 : s0;
//              scene f+0xeb8 = s2; item+0xb8 = s2       (c6 +0x2a8; rank 6)
//   item+0xbc = G f+0x2ac (loaded at 0x80494bcc)          (c6 +0x2ac)
//   item+0x40..+0x47 = G q+0x29c (x, y: c6 +0x230, +0x234; rank 6's +0x234 is the player y)
//   item+0x48 = G f+0x2a4 (c6 +0x238)                    item+0x4c = G f+0x2a8 (loaded at 0x80494bc8; c6 +0x23c)
// (G = *[g_84c9e740], the player/focus object; docs/graphics/blocks-environment.md "Recipe: the player and wind
// words")
//
// Caller: env_procedural_update (after env_procedural_tail_a, before env_procedural_tail_b).
// Fields read (owner):
//   scene f+0xddc, +0xde0, +0xdec..+0xdf8, +0xeb0, +0xeb4, +0xeb8
//     df8 / dec..df4: game logic, f_803e9130 (from wm_mgr_update 0x803ec480 +0xa14) out of the weather manager's
//     W+0x1320 (C, earlier read; not scene_env_wm_apply); eb4: scene_env_wm_apply 0x803dd114..0x803dd124
//     (scvtf w[wm+0x864] * 1/3600); eb0: 0x803dd104; eb8: this function's own history (also written at
//     0x803dc014 into a different object, [g_84c9e870]+0xe000+0xeb8)
//   frame f+0x3b40 (engine: the frame's delta time, I from its use as a rate multiplier)
//   G f+0x29c..+0x2ac (game logic: f_832c4c40 0x832c6e1c, the player actor position)
//   g_83e6094c 1/24 (0x3d2aaaab), g_83e61430 1/120 (0x3c088889), g_83e60144 -10000, g_83e61388 10000
#pragma once

#include "port/env_procedural_inputs.h"
#include "port/env_types.h"

namespace hr::port {

void env_procedural_player_wind(EnvScene& scene, const EnvFrame& frame, EnvItem& item, const EnvPlayerEarly& g);

}  // namespace hr::port
