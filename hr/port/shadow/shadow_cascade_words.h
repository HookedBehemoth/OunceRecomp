// UNVERIFIED. The camera block's sun-shadow cascade words: ubo_shadow_cascade_write 0x80425950's cascade part
// (0x80425b1c..0x80425ec4: B9..B27 and the disabled branch B40..B52; the values only). Test:
// hr/port/tests/shadow_cascade_words/.
//
// Not ported (the rest of the function, 880 instructions): the top part (0x80425950..0x80425b18: m11 = A+0xda0 or
// the identity, m10 = (A+0xe24, A+0xe28) or 0, the projection items' matrices via f_835c3b20), the local shadows'
// loop after it (0x80425ec8..: the two factors and 3x4s for ubo_projection_tex_write) and the member writes
// themselves. Each member write is: the block's alignment slot ([B]+0x28, unless it is [g_84cb56e0]) called (twice),
// dst = [view0+0x3f8] + the member's offset (table [view0+0x3f0], 12-byte entries: m7 +0x54, m8 +0x60, m9 +0x6c,
// m25 +0x12c) + row · 16 · fmt, fmt = g_83f49262 [4 · entry byte +0xa + (view0+0x42b bit 3 ? 1 : 0)]: fmt 4 a memcpy,
// else f_8353e530 (dst, src, 4, fmt, 4, [view0+0x3f8] + view0+0x420). m8 and m9 are stored as words (no fmt).
//
// The words (A the shadow module, view = b[a1+8], view0 = [a1+0x18], the first scene view):
//  - enabled when [A+8]+0xa40 == 1, +0x4e0 == 1, +0x19f8 bit 0 clear and A+0x360 bit (view & 31); F =
//    [A+0x280] + 0x15d0 · (view < A+0x278 ? view : 0);
//  - matrices[k] (m7 row k, m25 +0x40k), k = 0..3: k < F+0x250 (signed): R = [F+0x390] + 0x628 · (k < F+0x388 ? k :
//    0); R+0x2a8 (the texture matrix), times view0's inverse view (+0x30, 3x4; the product form of
//    shadow/cascade_record_fit.h step 1) when [A+8]+0x1bd8 == 1; else (and disabled) the 4x4 at g_84d65840 (game data,
//    adrp / add; Kokiri's run holds zeros but [3][3] = 1, not the identity);
//  - splits[k] (m8, m25 +0x110): k < F+0x250: [F+0x330][k + 1] - (A+0x370 bit 0 ? A+0x374 : +0); else
//    g_83e400f0[k] (0, FLT_MAX, FLT_MAX, FLT_MAX); disabled: (0, FLT_MAX, FLT_MAX, FLT_MAX);
//  - texel (m25 +0x100): (w, h, 1 / w, 1 / h), w = (float) F+0x408, h = (float) F+0x428 (scvtf); disabled: the 16
//    bytes at [g_84caa408];
//  - bias (m9, m25 +0x120): (cfg+0x1b38 / w, cfg+0x1b38 / h); disabled: (0, 0).
//
// Game state read (hr takes it from captures): the config bytes above and +0x1b38 / +0x1bd8, A+0x278 / 0x280 /
// 0x360 / 0x370 / 0x374, F+0x250 / 0x330 / 0x388 / 0x390 / 0x408 / 0x428, the records' R+0x2a8, view0's inverse view,
// the 4x4 at g_84d65840 and [g_84caa408]'s 16 bytes.
#pragma once

#include <cstdint>

#include "port/shadow/sun_shadow_view_update.h"

namespace hr::port::shadow {

/// The cascade words, in m25's order from its start (+0x00..+0x127)
struct ShadowCascadeWords {
    float matrices[4][16] = {};           // m7 rows 0..3; m25 +0x00 + 0x40k
    float texel[4] = {};                  // m25 +0x100
    float splits[4] = {};                 // m8; m25 +0x110
    float bias[2] = {};                   // m9; m25 +0x120
};

/// The inputs the engine takes from globals
struct ShadowCascadeWordDefaults {
    const float* identity = nullptr;      // the 4x4 at g_84d65840 (game data: zeros but [3][3] = 1 in Kokiri's run)
    const float* texel = nullptr;         // [g_84caa408] (0x83f28e30 in the image)
};

/// ubo_shadow_cascade_write's cascade words (x0 A, w27 = b[x1+8] the view, x21 = [x1+0x18]'s inverse view at +0x30)
void shadow_cascade_words(const SunShadowModuleView& a, uint8_t view, const float view0_inverse[12],
                          const ShadowCascadeWordDefaults& defaults, ShadowCascadeWords& out);

}  // namespace hr::port::shadow
