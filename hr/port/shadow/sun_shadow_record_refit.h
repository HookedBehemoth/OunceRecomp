// Verified against 0x807318b0..0x807319d4 on 2026-11-27 (coverage-driven: reached 74 / 74; hooks, NaN ops, widths
// read): 0 deviations. The x3 &kLispsmFitArg is one int32 where the engine's g_83f4990c is the pair (1, 1); type 1
// never reads it. The B6 sums' order only moves L by rounding, which the planes' face test does not show.
// f_807318b0 (74 instructions, 0x807318b0..0x807319d4, whole): sun_shadow_record_refit.
// Test: hr/port/tests/sun_shadow_record_refit/ (emu.py runs the engine under unicorn, host.cpp compares).
//
// A cascade record's refit after the view update: only for the fit byte R+0x614 == 1 (else nothing). It runs
// sun_shadow_lispsm_fit (R, R+0x2e8, 1, &g_83f4990c, 0, 0), the plain box fit of the light projection into R+0x238 /
// R+0x268 and R+0x618.. (type [g_84ca2d48][1] = 1), then L = unit(-light view row 2) (R+0x178, +0x17c, +0x180; zero at
// or below g_83e604ac, the infinite-length rescale by g_83e60efc, which negates) and cascade_planes_build (R.planes,
// R+0x238, R+0x268, &L, extrude 0, z -1, 1): the cull planes of the fitted box, with the light (face planes facing
// away from it dropped; no edge planes, extrude 0). Callers: sun_shadow_view_update 0x80731040 (+0x4b0) and
// f_83565750.
//
// hr/shadows.cpp has no counterpart: it builds no cull planes for the fitted box.
#pragma once

#include "port/shadow/depth_shadow_types.h"

namespace hr::port::shadow {

/// f_807318b0 (x0 R)
void sun_shadow_record_refit(CascadeFitRecord& r);

}  // namespace hr::port::shadow
