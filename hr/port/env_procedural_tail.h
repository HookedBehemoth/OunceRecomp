// Verified against 0x804980f0 .. 0x804982c0, 0x80498354 .. 0x80498b44, 0x80498b44 .. 0x80498b78, 0x80498f54 .. 0x80499040, 0x804990c4 .. 0x80499128 by line on 2026-11-27: 1 deviation fixed
//   fmaxnm_a64 (0x80498500, 0x80498508, 0x8049851c, 0x804986c4): FPMaxNum's rule (a quiet NaN against a
//     non-quiet-NaN becomes -inf; a signalling NaN propagates quieted), was "any NaN loses"
//   (f_831fad80 / f_831fada0, math_vec4_scale and the getters read; g_83e60aac / g_83e61094 / g_83e60944 /
//   g_83e60998 checked by bits)
// scene_env_procedural_update 0x80494700, phase 0, the stores after the fog sets:
//   env_procedural_tail_a  0x804980f0..0x804982bc (+ cold 0x80498f64..0x80498f94, 0x80499018..0x8049902c):
//     item+0x300 = [c60]f+0x29c; item+0x3c = the handle flag (env_procedural_handle_section); item+0x400..+0x41c from
//     [c50] (f_831fad80: +0x1258, +0x125c, +0x11a8, +0x1170; f_831fada0: +0x1168, +0x116c, +0x1170, 0);
//     scene f+0x14f0 and item+0x250..+0x25c from scene b+0x11a0..+0x11a3, b+0x1178 bit 5, f+0x14f8;
//     item+0x2c0..+0x2fc from the P getters bc/c8/a4/e0/d8/cc/dc, scene b+0xe80, w+0xe84, f+0xe88..+0xe90,
//     f+0xe78/+0xe7c (math_vec4_scale 0x834a5280, ported inline), f+0xdc4/+0xdc8, f+0xd80
//   env_procedural_tail_b  0x80498354..0x80498b14 (+ cold 0x80498b44..0x80498b6c, 0x80498f98..0x80499038):
//     item+0x1d0..+0x1dc, +0x218/+0x21c, +0x238..+0x24c, +0x220..+0x228, +0x1f0..+0x214 (and [ba8]f+0xc20),
//     +0x80..+0x8c, +0x2a0..+0x2bf, +0x1e0/+0x1e4, +0x1c0, +0x260/+0x264, +0x270..+0x27f, +0x38, +0x3f0..+0x3fc,
//     +0x20..+0x2c (the camera position), +0x230/+0x234, +0x420..+0x49f, +0x510..+0x51c; then the sun record
//     ([b30]), sun_shadow_split_update, f_80494020, [c00]f+0x310, the local light position and
//     light_local_shadow_update, the camera copies into scene+0xf08.. / +0xf48.. / +0xfa8.. / +0x10c8..,
//     [ca8] and f_80493950, f_80499c70, f_80366e00 (view 0), and the view small blocks under [c18]'s mutex
// (item offsets: c6 word = item offset + 0x1f0)
//
// Caller: env_procedural_update. Fields read (owner): the scene scalars above (game logic: scene_env_wm_apply
// 0x803da7d0 writes d58..d77, d78/d7c, dc4, dcc, dd0, dd4, e74/e78/e7c, ed0..ee3, ef0, 1504..150c, 1528..1584 among
// them; the others U), P's getters (file), [b30] f+0xb0/+0xb4 (engine: the sun), [ba8] (engine: shadows), frame
// records (engine), the camera record [view+0x18] (engine), G b+0x2e5 (game logic).
#pragma once

#include <cstdint>

#include "port/env_procedural_inputs.h"
#include "port/env_types.h"

namespace hr::port {

void env_procedural_tail_a(EnvScene& scene, EnvItem& item, float handle_flag);
void env_procedural_tail_b(EnvScene& scene, EnvFrame& frame, EnvView& view, EnvItem& item, uint32_t idx,
                           const EnvGlobals& globals);

}  // namespace hr::port
