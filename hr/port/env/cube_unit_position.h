// Check (re-run after the EnvCubeUnitPool change): seed 1, 3000 cases, 0 differ, 115 / 120 reached.
// UNVERIFIED by line. env_cube_unit_position 0x8034d860 (69 instructions, whole) and f_8034d790 (51 instructions, whole;
// named env_cube_request_link here), the capture request of the probe cube's next raw cube. Test:
// hr/port/tests/env_cube_unit_position (engine vs port under emulation, bitwise).
//
// Translation unit: 0x8034d790..0x8034d974, two adjacent functions. Likely original unit (I): the probe cube copy
// (the 0x50-byte [R+0xbf0] object of probe_cube_copy_ctor 0x80ddc310) and its cube unit's request list.
//
// env_cube_unit_position (O = the probe cube copy object) -> 1 when it made a request, else 0:
//  - nothing (0) unless O+0x40 bit 0; L = [O+8] (the owner); nothing unless w L+0x238 >= 2 (unsigned);
//  - the unit node: from the head L+0x228, b O+0x3b + 1 steps forward (node +8) when b O+0x3b < count / 2, else
//    max(count - b - 1, 0) + 1 steps back (node +0) (32-bit); the unit U = node - (int32) L+0x23c (a null node faults
//    in the engine: w[0x2d78] is read from address 0x2d78);
//  - nothing unless U+0x2d78 bit 0 and U+0x190 | U+0x198 == 0;
//  - O+0x3d (int8) - 1 >= 0: O+0x3d = that, 0 (a frame delay);
//  - else nothing when O+0x40 bit 7; else U+0x278 = O+0x20 (8 bytes), U+0x280 = O+0x28 (4: the eye, word copies),
//    U+0x2d78 &= ~2, f_8034d790(L, U), O+0x3b ^= 1, O+0x18 = (W - 1 > O+0x1c) ? W - 1 : O+0x1c (fcsel gt: NaN takes
//    O+0x1c), 1.
//
// f_8034d790 (L, U) -> 1 when U was linked: 0 unless U+0x180 | U+0x188 != 0, U+0x190 | U+0x198 == 0 and U+0x2d70 == 0;
// then under L's mutex (L+0x660; the hooks) the same test again, and when it holds: the node N = U + (int32) L+0x254
// goes before the request list's sentinel L+0x240 (a push back: N+0 = the sentinel's prev, N+8 = the sentinel, the old
// prev's +8 = N, the sentinel's prev = N; the null test on the old prev is the engine's), L+0x250 += 1.
// L is [O+8]: I, the unit pool at the cube manager's +0x848 (the same mutex and list offsets as env_cube_unit_request,
// env/cube_frame_setup.h, which pops these requests).
//
// Inputs, all game state (hr takes them from captures): O (its eye +0x20 and the counters), L's lists, the units'
// fields. The writer of O+0x20 (the eye) is not found here: U. Written: U's eye and flags, O+0x3b / +0x3d / +0x18, L's
// request list. The face cameras read U's eye in env_cube_frame_setup (env/cube_frame_setup.h).
// Hooks: os_lock_mutex 0x83c62460 / os_unlock_mutex 0x83c62470 (L+0x660). Not reached by the test: the null node.
#pragma once

#include <cstdint>

#include "port/env/cube_types.h"

namespace hr::port::env {

/// f_8034d790 (L, U)
bool env_cube_request_link(EnvCubeUnitPool& owner, EnvCubeUnit& unit);

/// env_cube_unit_position 0x8034d860 (O)
bool env_cube_unit_position(EnvCubeProbeCopy& o);

}  // namespace hr::port::env
